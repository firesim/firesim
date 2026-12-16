// See LICENSE for license details.

package midas.core

import chisel3._
import chisel3.util._

import freechips.rocketchip.amba.axi4._
import org.chipsalliance.cde.config.Parameters
import freechips.rocketchip.diplomacy._

import midas.widgets._
import midas.targetutils.FireSimQueueHelper

import firesim.lib.bridgeutils._

/** Where an FPGAManagedStreamEngine writes the streams it sources.
  *
  * This is a property of an *engine instance*, not of the host platform: a single design may carry one engine of each
  * kind (e.g. F2 doing host DMA for bridge streams while FireAxe partitioning drives a peer FPGA), and they share only
  * the physical PCIM port.
  */
sealed trait FPGAManagedStreamTarget

/** Write into a circular buffer in host DRAM, drained by the driver. Requires credit accounting, since the CPU consumes
  * asynchronously, and prefers large (page-sized) bursts for PCIe efficiency.
  */
case object HostMemoryTarget extends FPGAManagedStreamTarget

/** Write into a peer FPGA's BAR (FireAxe partitioning). There is no consumer to grant credits, and latency matters more
  * than bandwidth, so transfers are issued per beat.
  */
case object PeerFPGATarget extends FPGAManagedStreamTarget

class WriteMetadata(val numBeatsWidth: Int) extends Bundle {
  val numBeats = Output(UInt(numBeatsWidth.W))
  val isFlush  = Output(Bool())
}

class FPGAManagedStreamEngine(
  p:          Parameters,
  val params: StreamEngineParameters,
  val target: FPGAManagedStreamTarget = HostMemoryTarget,
) extends StreamEngine(p) {
  require(sinkParams.isEmpty, "FPGAManagedStreamEngine does not currently support FPGA-sunk streams.")

  // Beats refers to 512b words moving over a stream
  val beatBytes = BridgeStreamConstants.streamWidthBits / 8

  // For P2P, send an AXI4 transaction per beat rather than accumulating 4kB:
  // waiting for a full page wastes PCIe bandwidth when partitioning, where
  // latency dominates. Host DMA wants the opposite -- page-sized bursts, so a
  // drain is one large transfer rather than thousands of small ones.
  val streamEngineForP2P = target == PeerFPGATarget
  val pageBytes          = if (streamEngineForP2P) beatBytes else 4096
  val pageBeats          = pageBytes / beatBytes

  def maxFlightForStream(params: StreamSourceParameters): Int =
    (params.fpgaBufferDepth * beatBytes) / pageBytes

  val cpuManagedAXI4NodeOpt = None

  val (fpgaManagedAXI4NodeOpt, toCPUNode) = if (hasStreams) {
    // The implicit val defined in StreamEngine is not accessible here; Make a
    // duplicate that can be referenced by diplomatic nodes
    implicit val pShadow = p
    val xbar             = AXI4Xbar()
    val toCPUNode        = AXI4MasterNode(
      sourceParams.map { p =>
        AXI4MasterPortParameters(Seq(AXI4MasterParameters(name = p.name, maxFlight = Some(maxFlightForStream(p)))))
      }
    )
    xbar :=* AXI4Buffer() :=* toCPUNode
    (Some(xbar), Some(toCPUNode))
  } else {
    (None, None)
  }

  lazy val module = new WidgetImp(this) {
    val io = IO(new WidgetIO)

    case class ToCPUStreamDriverParameters(
      name:                      String,
      fpgaBufferDepth:           Int,
      toHostPhysAddrHighAddr:    Int,
      toHostPhysAddrLowAddr:     Int,
      bytesAvailableAddr:        Int,
      bytesConsumedAddr:         Int,
      toHostStreamDoneInitAddr:  Int,
      toHostStreamFlushAddr:     Int,
      toHostStreamFlushDoneAddr: Int,
    )

    // Invoke this in the module implementation
    def elaborateToHostCPUStream(
      channel:  DecoupledIO[UInt],
      axi4:     AXI4Bundle,
      chParams: StreamSourceParameters,
    ): ToCPUStreamDriverParameters = {

      require(
        BridgeStreamConstants.streamWidthBits == axi4.params.dataBits,
        "FPGAManagedStreamEngine requires stream widths to match FPGA-managed AXI4 data width",
      )
      val cpuBufferDepthBeats = chParams.fpgaBufferDepth
      require(cpuBufferDepthBeats > pageBeats)
      val cpuBufferSizeBytes  = (1 << log2Ceil(cpuBufferDepthBeats)) * (BridgeStreamConstants.streamWidthBits / 8)
      // This to simplify the hardware
      require(isPow2(cpuBufferSizeBytes))

      val toHostPhysAddrHigh = Reg(UInt(32.W))
      val toHostPhysAddrLow  = Reg(UInt(32.W))
      val bytesConsumedByCPU = RegInit(0.U(log2Ceil(cpuBufferSizeBytes + 1).W))

      // This sets up a double buffer that should give full throughput for a
      // single stream system. This queue could be grown under a multi-stream system.
      val outgoingQueueIO =
        FireSimQueueHelper.makeIO(UInt(BridgeStreamConstants.streamWidthBits.W), 2 * pageBeats, isFireSim = true)

      outgoingQueueIO.enq <> channel

      val writeCredits       = RegInit(cpuBufferSizeBytes.U(log2Ceil(cpuBufferSizeBytes + 1).W))
      val readCredits        = RegInit(0.U(log2Ceil(cpuBufferSizeBytes + 1).W))
      val writePtr           = RegInit(0.U(log2Ceil(cpuBufferSizeBytes).W))
      val doneInit           = RegInit(false.B)
      // Key assumption: write acknowledgements can be used as a synchronization
      // point, after which the CPU can read new data written into its circular
      // buffer. This tracks inflight requests, to increment read credits on
      // write acknowledgement, and to cap maxflight.
      val inflightBeatCounts = Module(
        new Queue(new WriteMetadata(log2Ceil(pageBeats + 1)), maxFlightForStream(chParams))
      )

      val idle :: sendAddress :: sendData :: Nil = Enum(3)
      val state                                  = RegInit(idle)
      val beatsToSendMinus1                      = RegInit(0.U(log2Ceil(pageBeats + 1).W))
      val requestBeats                           = Reg(UInt(log2Ceil(pageBeats + 1).W))
      val requestAddress                         = Reg(UInt(axi4.params.addrBits.W))

      // Ensure we do not cross page boundaries per AXI4 spec.
      val beatsToPageBoundary = if (streamEngineForP2P) {
        pageBeats.U
      } else {
        pageBeats.U - writePtr(log2Ceil(pageBytes) - 1, log2Ceil(beatBytes))
      }
      assert((beatsToPageBoundary > 0.U) && (beatsToPageBoundary <= (pageBeats.U)))

      // Establish the largest AXI4 write request we can make, by doing a min
      // reduction over the following bounds:
      val writeBounds = Seq(
        outgoingQueueIO.count,                 // Beats available for enqueue in local FPGA buffer
        writeCredits >> log2Ceil(beatBytes).U, // Space available in cpu buffer
        beatsToPageBoundary,
      ) // Length to end of page
      // NB: BeatsToPageBoundary covers the end of the circular buffer only because
      // we ensure the buffer size is a multiple of page size

      val writeableBeats       = writeBounds.reduce { (a, b) => Mux(a < b, a, b) }
      val requestBeatsMinus1   = requestBeats - 1.U

      // This register resets itself to 0 on cycles it is not set by the host
      // CPU.  If it is non-zero it was written to in the last cycle, and so we
      // know we can update credits.
      assert(
        !doneInit || (!(RegNext(bytesConsumedByCPU) =/= 0.U) || (bytesConsumedByCPU === 0.U)),
        "Back-to-back MMIO accesses, or incorrect toggling on bytesConsumedByCPU",
      )
      if (!streamEngineForP2P) {
        when(bytesConsumedByCPU =/= 0.U) {
          bytesConsumedByCPU := 0.U
          writeCredits       := writeCredits + bytesConsumedByCPU
          readCredits        := readCredits - bytesConsumedByCPU
        }
      }

      val doFlush, inFlush = RegInit(false.B)
      // The outgoing queue can hold two pages even when the configured CPU
      // buffer depth is only just larger than one page.
      val flushCounterWidth = log2Ceil(math.max(cpuBufferDepthBeats, 2 * pageBeats) + 1)
      val flushBeatsToIssue, flushBeatsToAck = RegInit(0.U(flushCounterWidth.W))

      assert(readCredits >= bytesConsumedByCPU, "Driver read more bytes than available in circular buffer.")
      assert(
        (writeCredits + bytesConsumedByCPU) <= cpuBufferSizeBytes.U,
        "Driver granted more write credit than physically allowable.",
      )

      switch(state) {
        is(idle) {
          doFlush := false.B
          when(doFlush && !inFlush && (outgoingQueueIO.count > 0.U)) {
            inFlush           := true.B
            flushBeatsToIssue := outgoingQueueIO.count
            flushBeatsToAck   := outgoingQueueIO.count
          }
          val start =
            (inflightBeatCounts.io.enq.ready) &&
              (writeableBeats =/= 0.U) &&
              ((flushBeatsToIssue =/= 0.U) || (writeableBeats === beatsToPageBoundary))

          when(start) {
            state          := sendAddress
            requestBeats   := writeableBeats
            requestAddress := Cat(toHostPhysAddrHigh, toHostPhysAddrLow) + writePtr
          }
        }
        is(sendAddress) {
          when(axi4.aw.fire) {
            state             := sendData
            beatsToSendMinus1 := requestBeatsMinus1
            writePtr          := writePtr + (requestBeats * beatBytes.U)
            if (!streamEngineForP2P) {
              writeCredits := writeCredits + bytesConsumedByCPU - (requestBeats * beatBytes.U)
            }
            flushBeatsToIssue := Mux(flushBeatsToIssue < requestBeats, 0.U, flushBeatsToIssue - requestBeats)
          }
        }
        is(sendData) {
          when(axi4.w.fire) {
            state             := Mux(axi4.w.bits.last, idle, sendData)
            beatsToSendMinus1 := beatsToSendMinus1 - 1.U
          }
        }
      }

      axi4.aw.valid      := (state === sendAddress)
      axi4.aw.bits.id    := 0.U
      // Queue occupancy and CPU credits can change while AW is stalled.
      axi4.aw.bits.addr  := requestAddress
      axi4.aw.bits.len   := requestBeatsMinus1
      axi4.aw.bits.size  := (log2Ceil(beatBytes)).U
      // This is assumed but not exposed by the PCIM interface, and is the
      // default transaction type supported by XDMA-backed AXI4 IFs anyways
      axi4.aw.bits.burst := AXI4Parameters.BURST_INCR
      // This to permit intermediate width adapters, etc, to pack narrower
      // transactions into larger ones, in the event we make this IF narrower than 512b
      axi4.aw.bits.cache := AXI4Parameters.CACHE_MODIFIABLE
      // Assume page-sized transfers for now
      // These fields are unused by F1 PCIM, but pick reasonable default values for future proofing
      axi4.aw.bits.prot  := 0.U // Unpriviledged, secure, data access
      axi4.aw.bits.qos   := 0.U // Default; unused
      axi4.aw.bits.lock  := 0.U // Normal, non-exclusive

      inflightBeatCounts.io.enq.valid         := axi4.aw.fire
      inflightBeatCounts.io.enq.bits.numBeats := requestBeats
      inflightBeatCounts.io.enq.bits.isFlush  := flushBeatsToIssue =/= 0.U

      axi4.w.valid              := (state === sendData) && outgoingQueueIO.deq.valid
      axi4.w.bits.data          := outgoingQueueIO.deq.bits
      axi4.w.bits.strb          := ((BigInt(1) << beatBytes) - 1).U
      axi4.w.bits.last          := beatsToSendMinus1 === 0.U
      outgoingQueueIO.deq.ready := (state === sendData) && axi4.w.ready

      // Write Response handling
      axi4.b.ready := true.B

      val ackBeats = inflightBeatCounts.io.deq.bits.numBeats
      val ackFlush = inflightBeatCounts.io.deq.bits.isFlush
      when(axi4.b.fire) {
        if (!streamEngineForP2P) {
          readCredits := readCredits + (ackBeats * beatBytes.U) - bytesConsumedByCPU
        }
        when(ackFlush) {
          val remainingBeatsToAck = Mux(ackBeats < flushBeatsToAck, flushBeatsToAck - ackBeats, 0.U)
          flushBeatsToAck := remainingBeatsToAck
          inFlush         := remainingBeatsToAck =/= 0.U
        }
      }
      inflightBeatCounts.io.deq.ready := axi4.b.fire
      assert(!axi4.b.valid || inflightBeatCounts.io.deq.valid)

      // We only use the write channels to implement FPGA-to-CPU streams
      axi4.ar.valid := false.B
      axi4.r.ready  := false.B

      // Register Driver-programmable MMIO registers
      ToCPUStreamDriverParameters(
        chParams.name,
        cpuBufferSizeBytes,
        attach(toHostPhysAddrHigh, s"${chParams.name}_toHostPhysAddrHigh", substruct                 = false),
        attach(toHostPhysAddrLow, s"${chParams.name}_toHostPhysAddrLow", substruct                   = false),
        attach(readCredits, s"${chParams.name}_bytesAvailable", ReadOnly, substruct                  = false),
        attach(bytesConsumedByCPU, s"${chParams.name}_bytesConsumed", substruct                      = false),
        attach(doneInit, s"${chParams.name}_toHostStreamDoneInit", substruct                         = false),
        attach(doFlush, s"${chParams.name}_toHostStreamFlush", substruct                             = false),
        attach(!(doFlush || inFlush), s"${chParams.name}_toHostStreamFlushDone", ReadOnly, substruct = false),
      )
    }

    val sourceDriverParameters = if (hasStreams) {
      val axi4Bundles = toCPUNode.get.out.map(_._1)
      (for (((axi4IF, streamIF), params) <- axi4Bundles.zip(streamsToHostCPU).zip(sourceParams)) yield {
        chisel3.experimental.prefix(params.name) {
          elaborateToHostCPUStream(streamIF, axi4IF, params)
        }
      }).toSeq
    } else {
      Seq()
    }

    genCRFile()

    override def genHeader(base: BigInt, memoryRegions: Map[String, BigInt], sb: StringBuilder): Unit = {
      def serializeStreamParameters(params: Seq[ToCPUStreamDriverParameters]): StdVector = {
        StdVector(
          "FPGAManagedStreams::StreamParameters",
          params.map(p => Verbatim(s"""|FPGAManagedStreams::StreamParameters(
                                       |  std::string(${CStrLit(p.name).toC}),
                                       |  ${UInt32(p.fpgaBufferDepth).toC},
                                       |  ${UInt64(base + p.toHostPhysAddrHighAddr).toC},
                                       |  ${UInt64(base + p.toHostPhysAddrLowAddr).toC},
                                       |  ${UInt64(base + p.bytesAvailableAddr).toC},
                                       |  ${UInt64(base + p.bytesConsumedAddr).toC},
                                       |  ${UInt64(base + p.toHostStreamDoneInitAddr).toC},
                                       |  ${UInt64(base + p.toHostStreamFlushAddr).toC},
                                       |  ${UInt64(base + p.toHostStreamFlushDoneAddr).toC}
                                       |)""".stripMargin)),
        )
      }

      val targetLiteral = target match {
        case HostMemoryTarget => "FPGAManagedStreams::Target::HostMemory"
        case PeerFPGATarget   => "FPGAManagedStreams::Target::PeerFPGA"
      }

      genConstructor(
        base,
        sb,
        "FPGAManagedStreamWidget",
        "fpga_managed_stream",
        Seq(Verbatim(targetLiteral), serializeStreamParameters(sourceDriverParameters)),
        "GET_MANAGED_STREAM_CONSTRUCTOR",
      )

    }
  }
}
