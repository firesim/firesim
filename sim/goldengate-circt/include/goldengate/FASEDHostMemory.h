// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
mlir::LogicalResult bindFASEDHostMemory(circt::firrtl::CircuitOp circuit,
                                      std::string &error);
// Bind constructor-sized FASED memory masters at an explicit active boundary,
// including a complete FPGA-managed global control wrapper. Preserve the
// legacy entry point's phase contract; run identical typed/clock/constructor
// and all-model preflight checks before publishing any wrapper or annotation.
mlir::LogicalResult attachFASEDHostMemory(circt::firrtl::CircuitOp circuit,
    llvm::StringRef inputBoundary, std::string &error);
}
