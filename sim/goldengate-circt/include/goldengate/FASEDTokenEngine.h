// See LICENSE for license details.
#pragma once
#include "goldengate/FASEDModels.h"
namespace goldengate {
mlir::LogicalResult addFASEDTokenEngine(circt::firrtl::CircuitOp circuit, std::string &error);
// Map complete constructor-ordered models on a selected active boundary using
// ordinary wrapper names. All channel, geometry, disabled-widget and shared
// endpoint checks precede mutation, including the last model.
mlir::LogicalResult attachFASEDTokenEngine(circt::firrtl::CircuitOp circuit,
    llvm::StringRef inputBoundary, std::string &error);
}
