// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Publish complete driver/interface collateral for the explicitly selected
// ordinary outgoing FPGA-managed engine and allocated control/memory boundary.
// Account for every actual catalog widget; unsupported or omitted constructors
// reject. All hardware/ABI checks and decoder embedding finish before the sole
// rawAnnotations update. Existing hardware, targets and literal data survive.
// Accept no prior header or an empty/canonical engine-only header. Repeated or
// conflicting publication rejects without changing caller IR.
mlir::LogicalResult prepareFPGAManagedDriverHeaders(
    circt::firrtl::CircuitOp circuit, llvm::StringRef inputBoundary,
    circt::firrtl::FModuleOp controlWrapper,
    circt::firrtl::FModuleOp streamEngine, llvm::StringRef targetName,
    std::string &error);
}
