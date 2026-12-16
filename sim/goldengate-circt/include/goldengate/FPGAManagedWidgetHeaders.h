// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
enum class FPGAManagedWidgetHeaderKind {
  SimulationMaster, ClockBridge, ResetPulse, UART, PeekPoke, BlockDev, LoadMem, TSI, DMI, FASED, GroundTest
};
// Emit selected non-stream driver fragments using complete allocated control
// routing and the existing bridge ABI validators. All selected native banks,
// MCR transports, decoded routes and host clocks must be live and unique.
// Requires a complete control graph and one existing .const.h annotation.
// A null engine is valid only when no stream producers or engine/fabric remain.
// Read-only, including on failure; preserve header on error. Memory drivers
// require realized physical memory/translation. Select LoadMem before a TSI
// bridge that uses it. Complete platform driver-registry assembly is separate.
mlir::LogicalResult prepareFPGAManagedWidgetHeaders(
    circt::firrtl::CircuitOp circuit,
    circt::firrtl::FModuleOp controlWrapper,
    circt::firrtl::FModuleOp streamEngine,
    llvm::ArrayRef<FPGAManagedWidgetHeaderKind> selected,
    std::string &header, std::string &error);
} // namespace goldengate
