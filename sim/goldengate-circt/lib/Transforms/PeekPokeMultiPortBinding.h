// See LICENSE for license details.
#pragma once
#include "goldengate/PeekPokeMultiPort.h"
#include "goldengate/RetainedAnnotationLiterals.h"
#include "goldengate/TargetUtils.h"
#include "goldengate/AnnotationClasses.h"
#include "llvm/ADT/DenseSet.h"
#include <functional>

namespace {
mlir::LogicalResult bindMultiPortPeekPoke(circt::firrtl::CircuitOp circuit,
    circt::firrtl::FModuleOp inner, mlir::ArrayAttr raw, mlir::DictionaryAttr bridge,
    unsigned bridgeIndex, std::string &error) {
  using namespace mlir;
  using namespace circt::firrtl;
  using namespace goldengate;
  using namespace goldengate::detail;
  auto reject = [&](llvm::StringRef reason) { error = reason.str(); return failure(); };
  PeekPokeLayout layout;
  if (failed(parsePeekPokeLayout(bridge.getAs<DictionaryAttr>("widgetConstructorKey"), layout, error)))
    return failure();
  auto mapping = bridge.getAs<DictionaryAttr>("channelMapping");
  if (!mapping || mapping.size() != layout.fields.size())
    return reject("PeekPoke channel mapping differs from the complete constructor");
  auto *ctx = circuit.getContext(); auto bit = UIntType::get(ctx, 1);
  llvm::DenseSet<unsigned> consumed;
  llvm::StringSet<> globals;
  llvm::SmallVector<unsigned> ports, annotations;
  StringAttr clock;
  for (auto &entry : layout.fields) {
    auto global = mapping.getAs<StringAttr>(entry.name);
    if (!global || !globals.insert(global.getValue()).second)
      return reject("PeekPoke channel is missing or aliases another channel");
    DictionaryAttr channel; unsigned channelIndex = 0;
    for (auto [index, attr] : llvm::enumerate(raw)) {
      auto row = dyn_cast<DictionaryAttr>(attr);
      auto cls = row ? row.getAs<StringAttr>("class") : StringAttr{};
      if (cls && cls == AnnotationClasses::ChannelConnection &&
          row.getAs<StringAttr>("globalName") == global) {
        if (channel) return reject("PeekPoke channel definition is ambiguous");
        channel = row; channelIndex = index;
      }
    }
    auto info = channel ? channel.getAs<DictionaryAttr>("channelInfo") : DictionaryAttr{};
    auto cls = info ? info.getAs<StringAttr>("class") : StringAttr{};
    auto latency = info ? info.getAs<IntegerAttr>("latency") : IntegerAttr{};
    auto endpoints = channel ? channel.getAs<ArrayAttr>(entry.input ? "sinks" : "sources") : ArrayAttr{};
    auto unbound = channel ? channel.getAs<ArrayAttr>(entry.input ? "sources" : "sinks") : ArrayAttr{};
    auto channelClock = channel ? channel.getAs<StringAttr>("clock") : StringAttr{};
    if (!cls || cls != AnnotationClasses::PipeChannel || !latency || latency.getInt() != 0 ||
        !endpoints || endpoints.size() != 1 || unbound && !unbound.empty() ||
        !channelClock || clock && clock != channelClock)
      return reject("PeekPoke needs distinct zero-latency boundary channels on one target clock");
    clock = channelClock;
    auto spelling = dyn_cast<StringAttr>(endpoints[0]);
    auto target = spelling ? resolveAnnotationTarget(circuit, spelling.getValue(), error) : std::nullopt;
    if (!target || target->module != inner || !target->port || !consumed.insert(*target->port).second)
      return reject("PeekPoke channel must resolve to a distinct active wrapper port");
    auto token = dyn_cast<BundleType>(inner.getPortType(*target->port));
    auto payload = token ? token.getElementIndex("bits") : std::nullopt;
    if (token != peekPokeToken(ctx, entry.type(ctx)) || !payload ||
        target->fieldID != token.getFieldID(*payload) ||
        inner.getPortDirection(*target->port) != (entry.input ? Direction::In : Direction::Out))
      return reject("PeekPoke channel direction, integer type or payload path differs from its constructor");
    ports.push_back(*target->port); annotations.push_back(channelIndex);
  }
  if (!isScalarClockAnnotationTarget(circuit, clock.getValue()))
    return reject("PeekPoke target clock must resolve to a scalar clock port or declaration");
  std::optional<unsigned> hostClock, hostReset;
  for (auto [i, port] : llvm::enumerate(inner.getPorts())) {
    if (port.name == "peekPokeBridge_cycle") return reject("PeekPoke cycle control already exists");
    if (port.name == "hostClock" && port.direction == Direction::In && isa<ClockType>(port.type)) hostClock = i;
    if (port.name == "hostReset" && port.direction == Direction::In && port.type == bit) hostReset = i;
  }
  if (!hostClock || !hostReset || consumed.count(*hostClock) || consumed.count(*hostReset))
    return reject("PeekPoke needs separate hostClock and synchronous hostReset inputs");
  bool used = false;
  circuit.walk([&](InstanceOp instance) { used |= instance.getModuleName() == inner.getName(); });
  if (used) return reject("PeekPoke binding requires an uninstantiated top wrapper");

  // All validation precedes materializing either module.
  OpBuilder b(ctx); auto loc = circuit.getLoc();
  auto engine = buildMultiPortPeekPokeEngine(circuit, layout);
  llvm::SmallVector<PortInfo> wrapperPorts;
  llvm::DenseMap<unsigned, unsigned> forwarded;
  for (auto [i, port] : llvm::enumerate(inner.getPorts())) if (!consumed.count(i)) {
    forwarded[i] = wrapperPorts.size(); wrapperPorts.push_back(port);
  }
  wrapperPorts.push_back({b.getStringAttr("peekPokeBridge_cycle"), peekPokeControl(ctx, layout), Direction::Out});
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper = b.create<FModuleOp>(loc, b.getStringAttr("GGPeekPokeCycleWrapper"), inner.getConventionAttr(), wrapperPorts);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim = b.create<InstanceOp>(loc, inner, "sim");
  auto producer = b.create<InstanceOp>(loc, engine, "PeekPokeBridgeModule_0");
  for (auto [i, port] : llvm::enumerate(inner.getPorts())) if (!consumed.count(i)) {
    Value outside = wrapper.getArgument(forwarded.lookup(i));
    b.create<ConnectOp>(loc, port.direction == Direction::In ? sim.getResult(i) : outside,
                              port.direction == Direction::In ? outside : sim.getResult(i));
  }
  b.create<StrictConnectOp>(loc, producer.getResult(0), wrapper.getArgument(forwarded.lookup(*hostClock)));
  b.create<StrictConnectOp>(loc, producer.getResult(1), wrapper.getArgument(forwarded.lookup(*hostReset)));
  for (auto [i, entry] : llvm::enumerate(layout.fields)) {
    Value token = b.create<SubfieldOp>(loc, producer.getResult(2), entry.name);
    b.create<ConnectOp>(loc, entry.input ? sim.getResult(ports[i]) : token,
                              entry.input ? token : sim.getResult(ports[i]));
  }
  b.create<ConnectOp>(loc, wrapper.getArgument(wrapper.getNumPorts() - 1), producer.getResult(3));
  std::string oldPrefix = "~" + circuit.getName().str(), newPrefix = "~GGPeekPokeCycleWrapper";
  std::string modulePrefix = "|" + inner.getName().str() + ">";
  std::function<Attribute(Attribute)> retarget = [&](Attribute attr) -> Attribute {
    if (auto value = dyn_cast<StringAttr>(attr)) {
      auto text = value.getValue();
      if (text == oldPrefix) return b.getStringAttr(newPrefix);
      if (!text.consume_front(oldPrefix + "|")) return attr;
      std::string suffix = "|" + text.str(); llvm::StringRef local(suffix);
      if (local.consume_front(modulePrefix)) {
        auto portName = local.take_front(local.find_first_of(".["));
        for (auto [i, port] : llvm::enumerate(inner.getPorts()))
          if (!consumed.count(i) && port.name.getValue() == portName) {
            suffix.replace(0, modulePrefix.size(), "|GGPeekPokeCycleWrapper>"); break;
          }
      }
      return b.getStringAttr(newPrefix + suffix);
    }
    if (auto list = dyn_cast<ArrayAttr>(attr)) {
      llvm::SmallVector<Attribute> values; for (auto value : list) values.push_back(retarget(value));
      return b.getArrayAttr(values);
    }
    if (auto dictionary = dyn_cast<DictionaryAttr>(attr)) {
      NamedAttrList values;
      for (auto value : dictionary)
        values.set(value.getName(), isRetainedAnnotationLiteral(value.getName().getValue()) ?
            value.getValue() : retarget(value.getValue()));
      return values.getDictionary(ctx);
    }
    return attr;
  };
  llvm::SmallVector<Attribute> updated;
  for (auto attr : raw) updated.push_back(retarget(attr));
  NamedAttrList bound(cast<DictionaryAttr>(updated[bridgeIndex]));
  bound.set("target", b.getStringAttr(newPrefix + "|GGPeekPokeCycleEngine>hPort"));
  updated[bridgeIndex] = bound.getDictionary(ctx);
  for (auto [i, entry] : llvm::enumerate(layout.fields)) {
    NamedAttrList channel(cast<DictionaryAttr>(updated[annotations[i]]));
    channel.set(entry.input ? "sources" : "sinks", b.getArrayAttr({
        b.getStringAttr(newPrefix + "|GGPeekPokeCycleEngine>hPort." + entry.name + ".bits")}));
    updated[annotations[i]] = channel.getDictionary(ctx);
  }
  circuit->setAttr("rawAnnotations", b.getArrayAttr(updated));
  circuit.setName(wrapper.getName());
  return success();
}
} // namespace
