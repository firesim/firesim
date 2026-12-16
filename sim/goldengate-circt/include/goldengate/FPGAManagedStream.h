// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>

namespace goldengate {
struct FPGAManagedStreamParameters {
  std::string moduleName;
  unsigned bufferDepth;
  bool peerToPeer = false;
};
// Materialize one complete FPGA-to-CPU stream and its seven decoded MCR words.
// Includes the synchronous outgoing FIFO and non-flowing acknowledgement FIFO.
// AXI is the per-stream 64-bit-address/512-bit-data boundary before arbitration;
// physical ID indexing, AXI buffers, MCRFile transport and platform CDC belong
// to the caller. No incoming streams are implemented by the Scala source.
// Validate all geometry/symbols before mutation. Leaves result unchanged on
// failure; preserves circuit identity, annotations and existing modules.
mlir::LogicalResult materializeFPGAManagedStream(
    circt::firrtl::CircuitOp circuit,
    const FPGAManagedStreamParameters &parameters,
    circt::firrtl::FModuleOp &result, std::string &error);
} // namespace goldengate
