// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Append original Cospike driver constructors after validating complete native
// engine/queue definitions, original FAME channel bindings, host clock/reset,
// and the live shared CPU stream allocation. Preserve IR and output body on
// rejection; mutate only the sole .const.h annotation after every plan passes.
mlir::LogicalResult prepareCospikeDriverHeader(circt::firrtl::CircuitOp circuit,
    std::string &error);
}
