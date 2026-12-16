// See LICENSE for license details.
#pragma once
#include "goldengate/FPGAManagedStreamEngine.h"

namespace goldengate {
struct FPGAManagedBridgeSource {
  FPGAManagedStreamSource parameters;
  std::string portName;
};

// Discover ordinary to-host FPGA-managed sources before CPU queue insertion.
// Preserve retained BridgeIO order, exact constructor identity, declared source
// capacities, unique live instance paths and host clock/reset forwarding.
// Supports raw Print, TracerV and Cospike producers; rejects unsupported stream widgets
// and incoming streams explicitly. Peer-FPGA/QSFP catalogs are separate.
// Reads only. Failure preserves the complete caller-owned source collection.
mlir::LogicalResult deriveFPGAManagedBridgeSources(
    circt::firrtl::CircuitOp circuit,
    llvm::SmallVectorImpl<FPGAManagedBridgeSource> &sources,
    std::string &error, llvm::StringRef sourceBoundary = {});

struct FPGAManagedBridgeOptions {
  std::string engineName = "GGFPGAManagedStreamEngine";
  std::string fabricName = "GGFPGAManagedStreamFabric";
  unsigned controlAddressBits = 12, controlIDBits = 1;
  unsigned addressBits = 22, physicalIDBits = 4;
};
// Discover and bind the complete ordinary to-host catalog, including the
// combined register file and physical AXI transport. Stage the entire batch;
// preserve circuit and caller host on failure. Empty lists omit the engine.
// Global widget/control allocation, bridge drivers and platform CDC follow.
mlir::LogicalResult mapFPGAManagedBridgeSources(
    circt::firrtl::CircuitOp circuit,
    const FPGAManagedBridgeOptions &options,
    circt::firrtl::FModuleOp &host, std::string &error);
} // namespace goldengate
