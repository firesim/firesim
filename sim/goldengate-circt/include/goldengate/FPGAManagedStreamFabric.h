// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
struct FPGAManagedStreamFabricOptions {
  std::string moduleName;
  unsigned sources = 1, addressBits = 64, physicalIDBits = 4;
};
// Original stream-engine/FPGATop node chain: one default AXI4Buffer per
// single-ID source, a one-output AXI4Xbar, a default output AXI4Buffer, then
// AXI4IdIndexer. Includes all five channels. Excess ID bits are an explicit
// AXI4ExtraId echo field, as in the source; no invented physical tag storage.
// Stage and verify before publishing; preserve caller output and IR on error.
// An unused zero-source fabric produces no modules and returns a null result.
mlir::LogicalResult materializeFPGAManagedStreamFabric(
    circt::firrtl::CircuitOp circuit,
    const FPGAManagedStreamFabricOptions &options,
    circt::firrtl::FModuleOp &fabric, std::string &error);
// Attach immediately after native stream-engine source binding. Preserve the
// engine/queues/MCRFile, consume its per-stream DMA pins, expose one complete
// fpga_managed interface and retarget copied top annotations. Read requests
// remain disabled, as in FPGAManagedStreamEngine. Platform CDC is separate.
mlir::LogicalResult attachFPGAManagedStreamFabric(
    circt::firrtl::CircuitOp circuit, circt::firrtl::FModuleOp engine,
    const FPGAManagedStreamFabricOptions &options, std::string &error);
}
