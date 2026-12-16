// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Emit the raw Print factories and allocated bridge constructor fragment from
// the actual ordinary engine, complete bank allocation and live control routes.
// Every Print host must be constructor-ordered and bound to that router. Other
// widget lanes may remain explicit at this selected intermediate stage; this
// does not authorize complete platform driver emission. Read-only; preserve
// both output strings on any error. Engine collateral is emitted separately.
mlir::LogicalResult prepareFPGAManagedPrintHeaders(
    circt::firrtl::CircuitOp circuit,
    circt::firrtl::FModuleOp controlWrapper,
    circt::firrtl::FModuleOp engine,
    llvm::ArrayRef<circt::firrtl::FModuleOp> hosts,
    std::string &allocatedHeader, std::string &decoderHeader,
    std::string &error);
}
