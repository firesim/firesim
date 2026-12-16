// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Validate the complete ordinary control/FPGA stream allocation, original raw
// Cospike engines/channels and live stream routes, then render original SDK
// constructors with the actual family-local widget and global stream indices.
// Cospike has no widget MMIO bank. Read-only; preserve header/IR on failure.
mlir::LogicalResult prepareFPGAManagedCospikeHeader(
    circt::firrtl::CircuitOp circuit, circt::firrtl::FModuleOp controlWrapper,
    circt::firrtl::FModuleOp streamEngine, std::string &header, std::string &error);
}
