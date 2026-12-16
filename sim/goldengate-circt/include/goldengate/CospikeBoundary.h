// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Attach independent source Cospike engines to all Cospike BridgeIO records at
// an uninstantiated active boundary. Consume only their latency-one UInt token
// ports; retain every other port, module and annotation identity. Validate all
// constructors, clocks, channel endpoints and generated names before mutation.
// Exposes one unbuffered 512-bit cospike_stream per bridge in annotation order.
// Queueing, global stream allocation and driver generation are separate stages.
mlir::LogicalResult attachCospikeTokenEngines(circt::firrtl::CircuitOp circuit,
    llvm::StringRef inputBoundary, llvm::StringRef wrapperName, std::string &error);
}
