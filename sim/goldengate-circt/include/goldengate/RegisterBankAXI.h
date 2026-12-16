// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Shared Lib.scala MCRFile transport for a freshly materialized nonempty bank.
// Bank ports include hostClock, hostReset and decoded mcr. Preserves the circuit
// identity and existing modules. Global allocation and attachment are separate.
mlir::LogicalResult materializeRegisterBankAXI(
    circt::firrtl::CircuitOp circuit, circt::firrtl::FModuleOp bank,
    unsigned addressBits, unsigned idBits, llvm::StringRef wrapperName,
    llvm::StringRef adapterName, circt::firrtl::FModuleOp &host,
    std::string &error);
}
