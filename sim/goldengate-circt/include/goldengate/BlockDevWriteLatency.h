// See LICENSE for license details.
#ifndef GOLDENGATE_BLOCKDEV_WRITE_LATENCY_H
#define GOLDENGATE_BLOCKDEV_WRITE_LATENCY_H
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Connect the write tracker completion to a one-entry DynamicLatencyPipe.
// Response scheduling consumes the exposed dequeue boundary in a later pass.
mlir::LogicalResult addBlockDevWriteLatency(circt::firrtl::CircuitOp circuit,
                                          std::string &error);
// Explicit active boundary for construction before global dispatch. Requires
// the same actual qualified reset, completion, timing and latency interfaces.
mlir::LogicalResult attachBlockDevWriteLatency(circt::firrtl::CircuitOp circuit,
    llvm::StringRef inputBoundary, std::string &error);
}
#endif
