// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
inline std::string indexedDMIName(llvm::StringRef name,unsigned index) {
  return name.str()+(index?"_"+std::to_string(index):"");
}
inline mlir::LogicalResult getDMIBridgeCount(circt::firrtl::CircuitOp circuit,
    unsigned &count,std::string &error) {
  unsigned found=0;
  if(auto raw=circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations"))
    for(auto attr:raw)if(auto row=mlir::dyn_cast<mlir::DictionaryAttr>(attr))
      found+=row.getAs<mlir::StringAttr>("class")=="firesim.lib.bridgeutils.BridgeIOAnnotation" &&
        row.getAs<mlir::StringAttr>("widgetClass")=="firechip.goldengateimplementations.DMIBridgeModule";
  auto flag=circuit->getAttr("goldengate.dmiEnabled"),number=circuit->getAttr("goldengate.dmiCount");
  auto enabled=mlir::dyn_cast_or_null<mlir::BoolAttr>(flag);
  auto n=mlir::dyn_cast_or_null<mlir::IntegerAttr>(number);
  if((flag&&(!enabled||enabled.getValue()!=bool(found))) ||
      (number&&(!n||mlir::isa<mlir::BoolAttr>(n)||n.getValue().getBitWidth()>64||n.getInt()!=found))) {
    error="DMI selection must match retained constructor count";return mlir::failure();
  }
  count=found;return mlir::success();
}
// Materialize the original DMIBridgeModule's two 16-entry FIFOs, countdown
// scheduler and twelve sampled/pulse registers. Ports are hostClock, hostReset,
// hPort (original nested DMI HostPort), and decoded mcr (Direction::Out).
// Source Widget.genWOReg permits address widths 0..32. Memory mode is retained
// literally in bridgeConstructor; it does not change widget hardware.
// Preflight all constructor fields and three module symbols before mutation.
// Circuit identity, existing modules/ports/annotations and result survive failure.
// Global FAME binding, AXI transport and driver generation are separate stages.
mlir::LogicalResult materializeDMIBridge(
    circt::firrtl::CircuitOp circuit, mlir::DictionaryAttr constructor,
    llvm::StringRef moduleName, circt::firrtl::FModuleOp &result,
    std::string &error);
// Build all constructor-ordered widgets and their shared MCRFile AXI transport
// without changing the active boundary. Preflight on a private circuit before
// mutating the original; existing operation handles remain valid on success.
mlir::LogicalResult materializeDMIBridgeHosts(circt::firrtl::CircuitOp circuit,
    unsigned addressBits,unsigned idBits,
    llvm::SmallVectorImpl<circt::firrtl::FModuleOp> &hosts,std::string &error);
// Consume all five channels for each instance on the current active boundary,
// preserving constructor literals and channel/clock identities. All instances
// are validated before adding any wrappers. Exposes indexed dmiBridge_ctrl.
mlir::LogicalResult attachDMIBridgeHosts(circt::firrtl::CircuitOp circuit,
    llvm::ArrayRef<circt::firrtl::FModuleOp> hosts,std::string &error);
mlir::LogicalResult bindDMIBridgeControl(circt::firrtl::CircuitOp circuit,
    std::string &error);
}
