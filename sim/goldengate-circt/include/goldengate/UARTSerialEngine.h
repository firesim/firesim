// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
#include <limits>
#include <set>
namespace goldengate {
// Keep the established singleton symbols; further constructors have stable
// indices in retained BridgeIO order, independent of baud rate or clock.
inline std::string indexedUARTName(llvm::StringRef name, unsigned index) {
  return name.str() + (index ? "_" + std::to_string(index) : "");
}
inline mlir::LogicalResult getUARTBridgeCount(circt::firrtl::CircuitOp circuit,
                                             unsigned &count, std::string &error) {
  auto enabledRaw = circuit->getAttr("goldengate.uartEnabled");
  auto enabled = mlir::dyn_cast_or_null<mlir::BoolAttr>(enabledRaw);
  auto raw = circuit->getAttr("goldengate.uartCount");
  auto value = mlir::dyn_cast_or_null<mlir::IntegerAttr>(raw);
  if ((enabledRaw && !enabled) || (raw && (!value ||
      value.getValue().getBitWidth() > 64 || value.getInt() <= 1 ||
      uint64_t(value.getInt()) > std::numeric_limits<unsigned>::max() ||
      (enabled && !enabled.getValue())))) {
    error = "UART count requires an enabled, positive constructor count greater than one";
    return mlir::failure();
  }
  count = value ? unsigned(value.getInt()) : enabled && !enabled.getValue() ? 0 : 1;
  {
    unsigned constructors = 0;
    if (auto annotations = circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations"))
      for (auto attr : annotations) {
        auto row = mlir::dyn_cast<mlir::DictionaryAttr>(attr);
        constructors += row && row.getAs<mlir::StringAttr>("class") == "firesim.lib.bridgeutils.BridgeIOAnnotation" &&
            row.getAs<mlir::StringAttr>("widgetClass") == "firechip.goldengateimplementations.UARTBridgeModule";
      }
    if ((value && constructors != count) || (!value && constructors > 1) || (!count && constructors)) {
      error = "UART count differs from retained constructor order";
      return mlir::failure();
    }
  }
  return mlir::success();
}
// Follow the pre-binding control input to its exact MCRFile instance. Equal
// Nasti types cannot distinguish independent UART register state.
inline mlir::LogicalResult validateUARTControlRoute(circt::firrtl::CircuitOp circuit,
    circt::firrtl::FModuleOp top, unsigned index, unsigned count, std::string &error) {
  using namespace circt::firrtl;
  auto reject = [&]() {
    error = "UART control input must reach its own instantiated MCRFile";
    return mlir::failure();
  };
  auto adapterName = indexedUARTName("GGUARTMCRFile", index);
  FModuleOp adapter;
  for (auto m : circuit.getOps<FModuleOp>()) if (m.getName() == adapterName) adapter = m;
  if (!adapter || adapter.getNumPorts() != 4 || adapter.getPortName(2) != "nasti" ||
      adapter.getPortDirection(2) != Direction::In) return reject();
  mlir::Value value;
  for (unsigned p = 0; p < top.getNumPorts(); ++p)
    if (top.getPortName(p) == indexedUARTName("uartBridge_ctrl", index) &&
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
      auto wrapper = index + 1 == count ? std::string("GGUARTBridgeControlWrapper") :
          "GGUARTBridgeControlWrapper_" + std::to_string(index);
      return owner.getName() == wrapper && instance.getName() == "crFile" && result.getResultNumber() == 2
          ? mlir::success() : reject();
    }
    owner = child; value = child.getArgument(result.getResultNumber());
  }
  return reject();
}
// Port UARTBridgeModule's token-driven serial engine.
mlir::LogicalResult addUARTSerialEngine(circt::firrtl::CircuitOp circuit,
                                        std::string &error);
// Add the oracle's two Queue(UInt(8.W), 128) byte buffers. The outer byte
// interfaces are the queue heads/tails used by subsequent UART MMIO mapping.
mlir::LogicalResult addUARTByteQueues(circt::firrtl::CircuitOp circuit,
                                     std::string &error);
// Replace the queue byte ports with UARTBridgeModule's six decoded MCR words.
mlir::LogicalResult addUARTMMIOBank(circt::firrtl::CircuitOp circuit,
                                   std::string &error);
}
