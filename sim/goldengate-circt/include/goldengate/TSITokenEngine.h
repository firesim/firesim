// See LICENSE for license details.
#ifndef GOLDENGATE_TSI_TOKEN_ENGINE_H
#define GOLDENGATE_TSI_TOKEN_ENGINE_H
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
#include <limits>
#include <set>
namespace goldengate {
inline std::string indexedTSIName(llvm::StringRef name, unsigned index) {
  return name.str() + (index ? "_" + std::to_string(index) : "");
}
inline mlir::LogicalResult getTSIBridgeCount(circt::firrtl::CircuitOp circuit,
    unsigned &count, std::string &error) {
  using namespace mlir;
  auto enabledRaw=circuit->getAttr("goldengate.tsiEnabled");
  auto enabled=dyn_cast_or_null<BoolAttr>(enabledRaw);
  auto raw=circuit->getAttr("goldengate.tsiCount");
  auto value=dyn_cast_or_null<IntegerAttr>(raw);
  if ((enabledRaw && !enabled) || (raw && (!value || isa<BoolAttr>(raw) ||
      value.getValue().getBitWidth()>64 || value.getInt()<=1 ||
      uint64_t(value.getInt())>std::numeric_limits<unsigned>::max() ||
      (enabled && !enabled.getValue())))) {
    error="TSI count requires an enabled constructor count greater than one";
    return failure();
  }
  unsigned selected=value?unsigned(value.getInt()):enabled && !enabled.getValue()?0:1;
  unsigned constructors=0;
  if(auto annotations=circuit->getAttrOfType<ArrayAttr>("rawAnnotations"))
    for(auto attr:annotations) if(auto row=dyn_cast<DictionaryAttr>(attr)) {
      auto cls=row.getAs<StringAttr>("class"), widget=row.getAs<StringAttr>("widgetClass");
      constructors+=cls && cls.getValue()=="firesim.lib.bridgeutils.BridgeIOAnnotation" &&
          widget && widget.getValue()=="firechip.goldengateimplementations.TSIBridgeModule";
    }
  if((value && constructors!=selected) || (!value && constructors>1) || (!selected && constructors)) {
    error="TSI count differs from retained constructor order";return failure();
  }
  count=selected;return success();
}

inline mlir::LogicalResult getTSIMemoryMode(mlir::DictionaryAttr key,
    bool &hasMemory, std::string &error) {
  hasMemory=false;
  auto cls=key ? key.getAs<mlir::StringAttr>("class") : mlir::StringAttr();
  if(!cls || cls.getValue()!="firechip.bridgeinterfaces.TSIBridgeParams") {
    error="TSI requires a TSIBridgeParams constructor";return mlir::failure();
  }
  auto raw=key.get("memoryRegionNameOpt");
  if(!raw || mlir::isa<mlir::UnitAttr>(raw)) return mlir::success();
  auto region=mlir::dyn_cast<mlir::StringAttr>(raw);
  if(!region || region.getValue().empty()) {
    error="TSI memory region must be None or a nonempty name";return mlir::failure();
  }
  hasMemory=true;return mlir::success();
}
inline mlir::LogicalResult validateTSIControlRoute(circt::firrtl::CircuitOp circuit,
    circt::firrtl::FModuleOp top, unsigned index, unsigned count, std::string &error) {
  using namespace circt::firrtl;
  auto reject = [&]() {
    error = "TSI control input must reach its own instantiated MCRFile";
    return mlir::failure();
  };
  auto adapterName = indexedTSIName("GGTSIMCRFile", index);
  FModuleOp adapter;
  for (auto m : circuit.getOps<FModuleOp>()) if (m.getName() == adapterName) adapter = m;
  if (!adapter || adapter.getNumPorts() != 4 || adapter.getPortName(2) != "nasti" ||
      adapter.getPortDirection(2) != Direction::In) return reject();
  mlir::Value value;
  for (unsigned p = 0; p < top.getNumPorts(); ++p)
    if (top.getPortName(p) == indexedTSIName("tsiBridge_ctrl", index) &&
        top.getPortDirection(p) == Direction::In && top.getPortType(p) == adapter.getPortType(2))
      value = top.getArgument(p);
  FModuleOp owner = top;
  std::set<std::pair<mlir::Operation *, unsigned>> visited;
  while (value) {
    auto argument = mlir::dyn_cast<mlir::BlockArgument>(value);
    if (!argument || !visited.emplace(owner.getOperation(), argument.getArgNumber()).second) return reject();
    mlir::Value dest; unsigned drivers = 0;
    for (auto &op : *owner.getBodyBlock()) {
      if (auto c = mlir::dyn_cast<ConnectOp>(op)) if (c.getSrc() == value) { dest = c.getDest(); ++drivers; }
      if (auto c = mlir::dyn_cast<StrictConnectOp>(op)) if (c.getSrc() == value) { dest = c.getDest(); ++drivers; }
    }
    auto result = mlir::dyn_cast_or_null<mlir::OpResult>(dest);
    auto instance = result ? mlir::dyn_cast<InstanceOp>(result.getOwner()) : InstanceOp{};
    if (drivers != 1 || !instance) return reject();
    FModuleOp child;
    for (auto m : circuit.getOps<FModuleOp>()) if (m.getName() == instance.getModuleName()) child = m;
    if (!child || result.getResultNumber() >= child.getNumPorts() ||
        child.getPortDirection(result.getResultNumber()) != Direction::In) return reject();
    if (child == adapter) {
      auto wrapper = index + 1 == count ? std::string("GGTSIBridgeControlWrapper") :
          "GGTSIBridgeControlWrapper_" + std::to_string(index);
      return owner.getName() == wrapper && instance.getName() == "crFile" && result.getResultNumber() == 2
          ? mlir::success() : reject();
    }
    owner = child; value = child.getArgument(result.getResultNumber());
  }
  return reject();
}

// TSIBridge HostPort scheduler; word queues and MMIO remain explicit boundaries.
mlir::LogicalResult addTSITokenEngine(circt::firrtl::CircuitOp circuit,
                                     std::string &error);
// Construct all independent engines on the selected active boundary, before
// global dispatch if needed. Preserve complete multi-bridge preflight and
// literal constructor/clock/channel text while transferring actual targets.
mlir::LogicalResult attachTSITokenEngine(circt::firrtl::CircuitOp circuit,
    llvm::StringRef inputBoundary, std::string &error);
}
#endif
