// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Current F2Config includes physical PCIM ports. Keep the legacy explicit
// selection for component fixtures representing the earlier F2 shell.
inline bool hasF2PCIM(circt::firrtl::CircuitOp circuit) {
  auto selected = circuit->getAttrOfType<mlir::BoolAttr>("goldengate.f2PCIM");
  return !selected || selected.getValue();
}
// EC2 F1 and F2 expose physical PCIM even when no bridge requests FPGA-managed
// streams. Preserve the legacy F2 default and select other platforms explicitly.
inline mlir::LogicalResult getPlatformHasPCIM(circt::firrtl::CircuitOp circuit,
    bool isF2, bool &enabled, std::string &error) {
  auto raw=circuit->getAttr("goldengate.platformHasPCIM");
  auto value=mlir::dyn_cast_or_null<mlir::BoolAttr>(raw);
  if(raw&&!value) {
    error="physical PCIM selection requires a boolean platform flag";
    return mlir::failure();
  }
  enabled=value?value.getValue():isF2&&hasF2PCIM(circuit);
  return mlir::success();
}
mlir::LogicalResult assembleF1Shim(circt::firrtl::CircuitOp circuit, std::string &error,
                                   bool isF2 = false,
                                   llvm::StringRef preLinkPath = "firesim_top",
                                   llvm::StringRef postLinkPath = "",
                                   unsigned controlAddressBits = 0);
}
