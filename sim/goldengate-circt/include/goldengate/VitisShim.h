// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Assemble VitisShim.scala's clock/reset, physical AXI converters and
// collateral around an uninstantiated FPGATop. The FPGA endpoint is tied off
// as in that source. Supports optional memory/DMA and one physical DRAM port.
// Unsupported boundaries and collateral collisions fail before mutation.
mlir::LogicalResult assembleVitisShim(circt::firrtl::CircuitOp circuit,
                                     std::string &error);
}
