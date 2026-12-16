// See LICENSE for license details.
#pragma once
#include "goldengate/ControlAddressDecode.h"
#include <vector>
namespace goldengate {
struct FPGAManagedStreamSource {
  std::string name;
  unsigned depth;
  unsigned widthBytes = 64;
};
struct FPGAManagedStreamEngineParameters {
  std::string moduleName;
  std::vector<FPGAManagedStreamSource> sources, sinks;
  bool peerToPeer = false;
  unsigned controlAddressBits = 12, controlIDBits = 1;
};
// Build all ordered source controllers and one combined MCRFile transport.
// Each dma_N_* is the original per-stream AXI boundary before buffers/xbar;
// it is not a physical platform port. Empty source/sink lists succeed without
// changing IR and return a null host, as FPGATop omits an unused stream engine.
// Sink streams reject, matching the source. Stage/verify before publication.
mlir::LogicalResult materializeFPGAManagedStreamEngine(
    circt::firrtl::CircuitOp circuit,
    const FPGAManagedStreamEngineParameters &parameters,
    circt::firrtl::FModuleOp &host, std::string &error);
// Validate live generated controllers, queues, combined register wiring and
// MCRFile against their complete expected definitions. No marker-only trust.
mlir::LogicalResult validateFPGAManagedStreamEngine(
    circt::firrtl::CircuitOp circuit, circt::firrtl::FModuleOp host,
    FPGAManagedStreamEngineParameters &parameters, std::string &error);
// Also validate source/clock/control binding and unique live reachability.
// Read-only; preserve parameters on failure. Used before transport attachment
// as well as by driver generation.
mlir::LogicalResult validateFPGAManagedStreamEngineBinding(
    circt::firrtl::CircuitOp circuit, circt::firrtl::FModuleOp host,
    FPGAManagedStreamEngineParameters &parameters, std::string &error);
// Consume top-level outgoing Decoupled512 ports in source catalog order.
// Expose fpga_stream_ctrl and fpga_stream_dma_N_*; preserve other ports and
// retarget copied top annotations. Physical arbitration/CDC remain separate.
// Validate all boundaries before mutation and reject repeat attachment.
mlir::LogicalResult attachFPGAManagedStreamEngine(
    circt::firrtl::CircuitOp circuit, circt::firrtl::FModuleOp host,
    llvm::ArrayRef<llvm::StringRef> sourcePorts, std::string &error);
// Use caller-supplied global allocation and widget index. Require a uniquely
// live attachment and validate all hardware/wiring before emitting a driver
// constructor. Append the sole .const.h annotation atomically; return snippet.
mlir::LogicalResult prepareFPGAManagedStreamHeader(
    circt::firrtl::CircuitOp circuit, circt::firrtl::FModuleOp host,
    const ControlMMIORegion &region, unsigned widgetIndex,
    std::string &header, std::string &error);
}
