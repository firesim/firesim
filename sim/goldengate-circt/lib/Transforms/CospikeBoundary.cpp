// See LICENSE for license details.
// Source: CospikeBridgeModule and FPGATop HostPortIOConnectChannels2Port.
#include "goldengate/CospikeBoundary.h"
#include "goldengate/CospikeConfig.h"
#include "goldengate/CospikeTokenEngine.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/TargetUtils.h"
#include "mlir/IR/Builders.h"
#include <functional>
using namespace mlir;
using namespace circt::firrtl;

LogicalResult goldengate::attachCospikeTokenEngines(CircuitOp circuit,
    llvm::StringRef inputBoundary, llvm::StringRef wrapperName, std::string &error) {
  auto reject = [&](llvm::StringRef why) { error = why.str(); return failure(); };
  if (inputBoundary.empty() || circuit.getName() != inputBoundary ||
      wrapperName.empty() || wrapperName.contains('\0') || wrapperName == inputBoundary)
    return reject("Cospike needs the selected active boundary and a distinct wrapper name");
  FModuleOp inner;
  for (auto module : circuit.getOps<FModuleLike>()) {
    if (module.getModuleName() == wrapperName) return reject("Cospike wrapper name already exists");
    if (module.getModuleName() == inputBoundary) inner = dyn_cast<FModuleOp>(module.getOperation());
  }
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!inner || !raw) return reject("Cospike needs a top module and retained annotations");
  struct Plan {
    unsigned annotation;
    DictionaryAttr key, mapping;
    CospikeConfig config;
    SmallVector<unsigned> channels, ports;
    std::string engineName, streamName;
    OwningOpRef<FModuleOp> engine;
    FModuleOp inserted;
  };
  SmallVector<Plan, 0> plans;
  for (auto [index, attr] : llvm::enumerate(raw)) {
    auto row = dyn_cast<DictionaryAttr>(attr);
    if (!row || row.getAs<StringAttr>("class") != AnnotationClasses::BridgeIO ||
        row.getAs<StringAttr>("widgetClass") != "firechip.goldengateimplementations.CospikeBridgeModule") continue;
    std::string suffix = plans.empty() ? "" : "_" + std::to_string(plans.size());
    Plan plan;
    plan.annotation = index;
    plan.key = row.getAs<DictionaryAttr>("widgetConstructorKey");
    plan.mapping = row.getAs<DictionaryAttr>("channelMapping");
    plan.engineName = "GGCospikeTokenEngine" + suffix;
    plan.streamName = "cospike_stream" + suffix;
    if (!plan.config.parse(plan.key) || !plan.mapping || plan.mapping.size() != plan.config.names.size())
      return reject("Cospike needs a source-compatible constructor and complete channel mapping");
    plans.push_back(std::move(plan));
  }
  if (plans.empty()) return reject("Cospike boundary has no Cospike bridge constructor");
  auto *ctx = circuit.getContext();
  auto bit = UIntType::get(ctx, 1, false);
  SmallVector<unsigned> consumed;
  for (auto &plan : plans) {
    if (plan.engineName == wrapperName) return reject("Cospike engine name collides with wrapper");
    for (auto module : circuit.getOps<FModuleLike>())
      if (module.getModuleName() == plan.engineName) return reject("Cospike engine name already exists");
    std::optional<StringAttr> bridgeClock;
    for (auto [localIndex, local] : llvm::enumerate(plan.config.names)) {
      auto global = plan.mapping.getAs<StringAttr>(local);
      if (!global) return reject("Cospike channel mapping is incomplete");
      DictionaryAttr channel;
      unsigned annotationIndex = 0;
      for (auto [i, attr] : llvm::enumerate(raw)) {
        auto row = dyn_cast<DictionaryAttr>(attr);
        if (row && row.getAs<StringAttr>("class") == AnnotationClasses::ChannelConnection && row.getAs<StringAttr>("globalName") == global) {
          if (channel) return reject("Cospike channel identity is not unique");
          channel = row; annotationIndex = i;
        }
      }
      auto info = channel ? channel.getAs<DictionaryAttr>("channelInfo") : DictionaryAttr{};
      auto latency = info ? info.getAs<IntegerAttr>("latency") : IntegerAttr{};
      auto clock = channel ? channel.getAs<StringAttr>("clock") : StringAttr{};
      auto sources = channel ? channel.getAs<ArrayAttr>("sources") : ArrayAttr{};
      auto sinks = channel ? channel.getAs<ArrayAttr>("sinks") : ArrayAttr{};
      if (!info || info.getAs<StringAttr>("class") != AnnotationClasses::PipeChannel ||
          !latency || latency.getInt() != 1 || !sources || sources.size() != 1 ||
          (sinks && !sinks.empty()) || !clock ||
          !isScalarClockAnnotationTarget(circuit, clock.getValue()))
        return reject("Cospike needs latency-one source-only channels with a clock");
      if (bridgeClock && *bridgeClock != clock) return reject("Cospike channels have different target clocks");
      bridgeClock = clock;
      auto target = dyn_cast<StringAttr>(sources[0]);
      auto resolved = target ? resolveAnnotationTarget(circuit, target.getValue(), error) : std::nullopt;
      if (!resolved || resolved->module != inner || !resolved->port)
        return reject("Cospike channel must resolve to the active boundary token");
      unsigned index = *resolved->port;
      auto token = dyn_cast<BundleType>(inner.getPortType(index));
      auto bits = token ? token.getElementIndex("bits") : std::nullopt;
      if (!token || token.getElements().size() != 3 || !bits ||
          resolved->fieldID != token.getFieldID(*bits) ||
          token.getElement("bits")->isFlip || token.getElement("bits")->type != UIntType::get(ctx, plan.config.widths[localIndex], false) ||
          !token.getElement("valid") || token.getElement("valid")->isFlip || token.getElement("valid")->type != bit ||
          !token.getElement("ready") || !token.getElement("ready")->isFlip || token.getElement("ready")->type != bit ||
          inner.getPortDirection(index) != Direction::Out)
        return reject("Cospike needs an output Decoupled UInt token of the original width");
      if (llvm::is_contained(consumed, index)) return reject("Cospike bridges share a channel endpoint");
      consumed.push_back(index); plan.ports.push_back(index); plan.channels.push_back(annotationIndex);
    }
  }
  std::optional<unsigned> clock, reset;
  for (auto [index, port] : llvm::enumerate(inner.getPorts())) {
    for (auto &plan : plans)
      if (port.name == plan.streamName) return reject("Cospike stream port already exists");
    if (port.name == "hostClock" && port.direction == Direction::In && isa<ClockType>(port.type)) clock = index;
    if (port.name == "hostReset" && port.direction == Direction::In && port.type == bit) reset = index;
  }
  bool used = false;
  circuit.walk([&](InstanceOp instance) { used |= instance.getModuleName() == inputBoundary; });
  if (!clock || !reset || used) return reject("Cospike needs host clock/reset and an uninstantiated active boundary");
  // Stage all independent definitions without changing the caller's circuit.
  for (auto &plan : plans)
    if (failed(buildCospikeTokenEngine(*ctx, circuit.getLoc(), plan.key, plan.engineName, plan.engine, error))) return failure();

  OpBuilder b(ctx);
  auto loc = circuit.getLoc();
  SmallVector<PortInfo> ports;
  SmallVector<unsigned> copied;
  for (auto [index, port] : llvm::enumerate(inner.getPorts()))
    if (!llvm::is_contained(consumed, index)) { copied.push_back(index); ports.push_back(port); }
  for (auto &plan : plans) {
    ports.push_back({b.getStringAttr(plan.streamName), plan.engine->getPortType(3), Direction::Out});
    plan.inserted = plan.engine.release();
    circuit.getBodyBlock()->getOperations().push_front(plan.inserted.getOperation());
  }
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper = b.create<FModuleOp>(loc, b.getStringAttr(wrapperName), inner.getConventionAttr(), ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim = b.create<InstanceOp>(loc, inner, "sim");
  auto field = [&](Value value, llvm::StringRef name) -> Value { return b.create<SubfieldOp>(loc, value, name); };
  auto both = [&](Value a, Value c) -> Value { return b.create<AndPrimOp>(loc, a, c); };
  auto one = [&]() -> Value { return b.create<ConstantOp>(loc, bit, APInt(1, 1)); };
  auto connect = [&](Value dest, Value source) { b.create<StrictConnectOp>(loc, dest, source); };
  for (auto [j, i] : llvm::enumerate(copied)) {
    Value external = wrapper.getBodyBlock()->getArgument(j);
    bool input = inner.getPortDirection(i) == Direction::In;
    b.create<ConnectOp>(loc, input ? sim.getResult(i) : external, input ? external : sim.getResult(i));
  }
  auto outer = [&](unsigned index) { return wrapper.getBodyBlock()->getArgument(llvm::find(copied, index) - copied.begin()); };
  for (auto [bridge, plan] : llvm::enumerate(plans)) {
    auto engine = b.create<InstanceOp>(loc, plan.inserted, "CospikeBridgeModule_" + std::to_string(bridge));
    connect(engine.getResult(0), outer(*clock)); connect(engine.getResult(1), outer(*reset));
    Value payload = field(engine.getResult(2), "hBits");
    Value toHost = field(engine.getResult(2), "toHost"), fromHost = field(engine.getResult(2), "fromHost");
    Value allValid = one();
    for (unsigned port : plan.ports) allValid = both(allValid, field(sim.getResult(port), "valid"));
    connect(field(toHost, "hValid"), allValid);
    connect(field(fromHost, "hReady"), one());
    for (auto [local, port] : llvm::enumerate(plan.ports)) {
      Value token = sim.getResult(port), ready = field(toHost, "hReady");
      for (unsigned other : plan.ports)
        if (other != port) ready = both(ready, field(sim.getResult(other), "valid"));
      connect(field(token, "ready"), ready);
      connect(field(payload, plan.config.names[local]), field(token, "bits"));
    }
    b.create<ConnectOp>(loc, wrapper.getBodyBlock()->getArgument(copied.size() + bridge), engine.getResult(3));
  }
  // Copied boundary targets move outward; consumed token targets stay on the
  // retained inner module. Preserve all other nested annotation payloads.
  std::string oldPrefix = "~" + inputBoundary.str(), newPrefix = "~" + wrapperName.str();
  std::string innerPrefix = "|" + inner.getName().str() + ">";
  std::function<Attribute(Attribute)> retarget = [&](Attribute attr) -> Attribute {
    if (auto text = dyn_cast<StringAttr>(attr)) {
      auto value = text.getValue();
      if (value == oldPrefix) return b.getStringAttr(newPrefix);
      if (!value.consume_front(oldPrefix + "|")) return attr;
      std::string suffix = "|" + value.str(); llvm::StringRef tail(suffix);
      if (tail.consume_front(innerPrefix)) {
        auto name = tail.take_front(tail.find_first_of(".["));
        for (unsigned index : copied)
          if (name == inner.getPortName(index)) { suffix.replace(0, innerPrefix.size(), "|" + wrapperName.str() + ">"); break; }
      }
      return b.getStringAttr(newPrefix + suffix);
    }
    if (auto array = dyn_cast<ArrayAttr>(attr)) {
      SmallVector<Attribute> values; for (auto a : array) values.push_back(retarget(a)); return b.getArrayAttr(values);
    }
    if (auto dict = dyn_cast<DictionaryAttr>(attr)) {
      NamedAttrList values; for (auto a : dict) values.set(a.getName(), retarget(a.getValue())); return values.getDictionary(ctx);
    }
    return attr;
  };
  SmallVector<Attribute> annotations;
  for (auto a : raw) annotations.push_back(retarget(a));
  for (auto &plan : plans) {
    NamedAttrList bridge(cast<DictionaryAttr>(annotations[plan.annotation]));
    bridge.set("target", b.getStringAttr(newPrefix + "|" + plan.engineName + ">hPort"));
    annotations[plan.annotation] = bridge.getDictionary(ctx);
    for (auto [j, index] : llvm::enumerate(plan.channels)) {
      NamedAttrList channel(cast<DictionaryAttr>(annotations[index]));
      channel.set("sinks", b.getArrayAttr({b.getStringAttr(newPrefix + "|" + plan.engineName + ">hPort.hBits." + plan.config.names[j])}));
      annotations[index] = channel.getDictionary(ctx);
    }
  }
  circuit->setAttr("rawAnnotations", b.getArrayAttr(annotations));
  circuit.setName(wrapperName);
  return success();
}
