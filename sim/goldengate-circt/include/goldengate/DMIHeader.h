// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Append original dmibridge_t constructors only after checking live native
// widgets, both FIFOs, MCR transports, allocations and memory translations.
// Original DMI always takes loadmem_t&, including memoryRegionNameOpt=None.
// All instances validate before the output annotation is changed.
mlir::LogicalResult prepareDMIHeader(circt::firrtl::CircuitOp,std::string &error);
}
