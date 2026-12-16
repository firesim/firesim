// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Assemble the ordinary FPGA-managed Vitis simulator from the real active
// post-FAME pipe boundary. Discover retained bridge counts, build their native
// hosts, allocate/bind every control bank, assemble memory, publish complete
// drivers and add the physical shim. Unknown bridge implementations reject.
// Stage the whole operation privately; failure preserves caller IR.
// controlAddressBits corresponds to CtrlNastiKey.addrBits; the source Vitis
// platform defaults to12, but permits an explicit parameter override.
mlir::LogicalResult assembleVitisSimulator(circt::firrtl::CircuitOp circuit,
    llvm::StringRef targetName, std::string &error,
    unsigned controlAddressBits = 12);
}
