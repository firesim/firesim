// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Buffer each ordered Cospike512bit producer with the source6144-entry
// synchronous-lookahead CPU stream queue. Expose a paired UInt13 count.
// Validate all active boundary ports and helper names before mutation;
// retain original producer targets on the inner module and transfer copied
// targets. Global CPU/FPGAManaged allocation and driver publication are later.
mlir::LogicalResult attachCospikeStreamQueues(circt::firrtl::CircuitOp circuit,
    llvm::StringRef inputBoundary, llvm::StringRef wrapperName, std::string &error);
}
