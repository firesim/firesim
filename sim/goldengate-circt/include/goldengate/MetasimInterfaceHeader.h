// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include "mlir/Support/LogicalResult.h"
#include "llvm/ADT/StringRef.h"
#include <string>

namespace goldengate {
// FPGATopImp.genHeader's GET_METASIM_INTERFACE_CONFIG section and genVHeader.
// Analyze aggregate FPGATop/F1Shim ports before adding .const.h and .const.vh
// output annotations. The supported U250 and F2 shells have one memory channel,
// CPU-managed AXI4, and no target QSFP/FPGA-managed endpoints. F2 exposes
// an inactive physical PCIM port and no physical QSFP ports. Bridge
// constructors are emitted by separate header preparation functions.
mlir::LogicalResult prepareMetasimInterfaceHeader(
    circt::firrtl::CircuitOp circuit, llvm::StringRef targetName,
    std::string &error, bool isF2 = false);
// Read-only fragments for an explicitly selected ordinary FPGA-managed
// boundary. Privately assemble/verify its actual FPGATop shell, then derive
// runtime configuration and Verilog macros from those real port types.
// A null stream engine requires an empty source catalog and produces no
// FPGA-managed runtime interface. CPU-managed legacy shell requirements remain
// on the legacy entry point.
// All outputs and the input circuit are preserved on error. Driver fragments
// and physical shim/CDC integration are separate.
struct MetasimInterfaceHeaders {
  std::string driver, verilog, partition;
};
mlir::LogicalResult prepareFPGAManagedMetasimInterfaceHeaders(
    circt::firrtl::CircuitOp circuit, llvm::StringRef inputBoundary,
    circt::firrtl::FModuleOp controlWrapper,
    circt::firrtl::FModuleOp streamEngine, llvm::StringRef targetName,
    MetasimInterfaceHeaders &headers, std::string &error);
} // namespace goldengate
