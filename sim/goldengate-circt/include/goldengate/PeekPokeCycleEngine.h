// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Connect typed PeekPoke channels and source-exact cycle scheduling.
mlir::LogicalResult addPeekPokeCycleEngine(circt::firrtl::CircuitOp circuit,
                                        std::string &error);
// Bind the STEP queue and constructor-sized decoded MCR bank. The historical
// reset-only constructor retains its original seven-word definition.
mlir::LogicalResult addPeekPokeMMIOBank(circt::firrtl::CircuitOp circuit,
                                     std::string &error);
} // namespace goldengate
