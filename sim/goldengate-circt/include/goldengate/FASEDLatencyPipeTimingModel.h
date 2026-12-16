// See LICENSE for license details.
#ifndef GOLDENGATE_FASED_LATENCY_PIPE_TIMING_MODEL_H
#define GOLDENGATE_FASED_LATENCY_PIPE_TIMING_MODEL_H
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Original SplitTransactionModel/LatencyPipe composition, including the optional
// single-bank LLC and AXI4Releaser. Runtime limits govern target pending counts;
// LLC memory write pairing uses its separate counter and AW queue occupancy.
// Adds an isolated dependency cluster atomically; does not change constructors,
// original operations, top identity or annotations. Production attachment and
// MMIO allocation are separate responsibilities.
mlir::LogicalResult materializeFASEDLatencyPipeTimingModel(
    circt::firrtl::CircuitOp circuit, unsigned capacity, bool useLLC,
    circt::firrtl::FModuleOp &result, std::string &error);
}
#endif
