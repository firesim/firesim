// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Wrap the explicitly selected ordinary FPGA-managed platform boundary with
// FPGATop clock/reset/ctrl/mem_N/fpga_managed_axi4 ports. Requires complete
// allocated control, optional actual engine/fabric, exact physical memory and unique
// host-clock forwarding. Preserves all old modules and literal annotations.
// A null engine requires an empty source catalog and omits the DMA endpoint.
// This is the platform-independent shell; physical shim and CDC are separate.
// The existing CPU-managed shell entry points retain their phase contracts.
mlir::LogicalResult attachFPGAManagedTopShell(
    circt::firrtl::CircuitOp circuit, llvm::StringRef inputBoundary,
    circt::firrtl::FModuleOp controlWrapper,
    circt::firrtl::FModuleOp streamEngine, std::string &error);
}
