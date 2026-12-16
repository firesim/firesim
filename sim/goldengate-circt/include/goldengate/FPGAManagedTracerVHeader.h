// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>

namespace goldengate {
// Emit every constructor-ordered raw TracerV driver from its actual global
// control route and ordinary FPGA-managed stream allocation. Regenerate the
// complete trigger bank and MCR transport, verify unique live producer/bank
// paths, clocks, decoded control and masked observations, and retain analyzed
// rational-clock metadata. Other explicitly unbound widget lanes may remain
// during intermediate construction. Preserve output and IR on any failure.
mlir::LogicalResult prepareFPGAManagedTracerVHeader(
    circt::firrtl::CircuitOp circuit,
    circt::firrtl::FModuleOp controlWrapper,
    circt::firrtl::FModuleOp engine,
    std::string &header, std::string &error);
} // namespace goldengate
