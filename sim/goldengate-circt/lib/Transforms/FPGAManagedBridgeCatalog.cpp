// See LICENSE for license details.
// Oracle: FPGATop's BridgeIO-ordered ListMap and StreamToHostCPU parameters.
#include "goldengate/FPGAManagedBridgeCatalog.h"
#include "goldengate/FPGAManagedStreamFabric.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/PrintBridgeHeader.h"
#include "goldengate/TargetUtils.h"
#include "goldengate/TracerVConfig.h"
#include "goldengate/CospikeValidation.h"
#include "circt/Dialect/FIRRTL/FIRRTLUtils.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Verifier.h"
#include "llvm/ADT/StringSet.h"
#include <algorithm>
#include <functional>
#include <map>

using namespace mlir;
using namespace circt::firrtl;
namespace {
bool nonStreaming(StringRef widget) {
  return llvm::is_contained(ArrayRef<StringRef>{
      "midas.widgets.PeekPokeBridgeModule", "midas.widgets.ResetPulseBridgeModule",
      "midas.widgets.ClockBridgeModule", "midas.widgets.AssertBridgeModule",
      "midas.widgets.AutoCounterBridgeModule", "midas.widgets.PlusArgsBridgeModule",
      "midas.widgets.TerminationBridgeModule", "midas.widgets.FuzzingUIntSourceBridgeModule",
      "midas.models.FASEDMemoryTimingModel",
      "firechip.goldengateimplementations.UARTBridgeModule",
      "firechip.goldengateimplementations.TSIBridgeModule",
      "firechip.goldengateimplementations.DMIBridgeModule",
      "firechip.goldengateimplementations.BlockDevBridgeModule",
      "firechip.goldengateimplementations.GroundTestBridgeModule"}, widget);
}

struct Catalog {
  CircuitOp circuit;
  FModuleOp top;
  std::map<std::string, FModuleOp> modules;
  using Drivers = std::map<circt::FieldRef, SmallVector<circt::FieldRef>>;
  std::map<Operation *, Drivers> groundDrivers;
  Catalog(CircuitOp c, StringRef boundary) : circuit(c) {
    for (auto m : c.getOps<FModuleOp>()) {
      modules[m.getName().str()] = m;
      if (m.getName() == boundary) top = m;
    }
  }
  FModuleOp find(StringRef name) {
    auto it = modules.find(name.str());
    return it == modules.end() ? FModuleOp{} : it->second;
  }
  std::optional<unsigned> port(FModuleOp module, StringRef name) {
    for (auto [i, p] : llvm::enumerate(module.getPorts()))
      if (p.name == name) return i;
    return std::nullopt;
  }
  bool direct(FModuleOp module, Value dest, Value source) {
    using Ref = circt::FieldRef;
    using Visitor = std::function<void(Ref, Ref)>;
    std::function<void(Type, Ref, Ref, bool, const Visitor &)> flatten =
        [&](Type type, Ref left, Ref right, bool flip, const Visitor &visit) {
      if (auto bundle = dyn_cast<BundleType>(type)) {
        for (auto [i, field] : llvm::enumerate(bundle.getElements())) {
          auto id = bundle.getFieldID(i);
          flatten(field.type, left.getSubField(id), right.getSubField(id), flip ^ field.isFlip, visit);
        }
      } else if (auto vector = dyn_cast<FVectorType>(type)) {
        for (unsigned i = 0; i < vector.getNumElements(); ++i) {
          auto id = vector.getFieldID(i);
          flatten(vector.getElementType(), left.getSubField(id), right.getSubField(id), flip, visit);
        }
      } else visit(flip ? right : left, flip ? left : right);
    };
    if (!groundDrivers.count(module.getOperation())) {
      auto &drivers = groundDrivers[module.getOperation()];
      for (auto &op : *module.getBodyBlock()) if (isa<ConnectOp, StrictConnectOp>(op)) {
        auto dest = op.getOperand(0), src = op.getOperand(1);
        flatten(dest.getType(), getFieldRefFromValue(dest), getFieldRefFromValue(src), false,
            [&](Ref d, Ref s) { drivers[d].push_back(s); });
      }
    }
    if (dest.getType() != source.getType()) return false;
    auto &drivers = groundDrivers.at(module.getOperation()); bool valid = true;
    flatten(dest.getType(), getFieldRefFromValue(dest), getFieldRefFromValue(source), false,
        [&](Ref d, Ref s) { auto it = drivers.find(d); valid &= it != drivers.end() && it->second.size() == 1 && it->second[0] == s; });
    return valid;
  }
  // Enumerate at most two instance paths: a shared definition with two live
  // instances cannot stand in for one bridge's allocated stream identity.
  bool path(FModuleOp target, SmallVectorImpl<InstanceOp> &result) {
    llvm::StringSet<> active;
    std::map<std::string, unsigned> counts;
    std::map<std::string, SmallVector<InstanceOp>> paths;
    bool cycle = false;
    std::function<unsigned(FModuleOp)> visit = [&](FModuleOp module) {
      auto name = module.getName().str();
      auto prior = counts.find(name); if (prior != counts.end()) return prior->second;
      if (!active.insert(module.getName()).second) { cycle = true; return 2u; }
      unsigned matches = module == target;
      SmallVector<InstanceOp> first;
      for (auto instance : module.getOps<InstanceOp>()) if (auto child = find(instance.getModuleName())) {
        auto childCount = visit(child);
        if (!matches && childCount) {
          first.push_back(instance);
          auto &suffix = paths[child.getName().str()];
          first.append(suffix.begin(), suffix.end());
        }
        matches = std::min(2u, matches + childCount);
      }
      active.erase(module.getName());
      paths[name] = std::move(first); counts[name] = matches;
      return matches;
    };
    if (visit(top) != 1 || cycle) return false;
    auto &path = paths[top.getName().str()]; result.assign(path.begin(), path.end());
    return true;
  }
  bool clocks(ArrayRef<InstanceOp> path) {
    auto *ctx = circuit.getContext();
    for (auto instance : path) {
      auto parent = instance->getParentOfType<FModuleOp>(), child = find(instance.getModuleName());
      for (bool reset : {false, true}) {
        auto outer = port(parent, reset ? "hostReset" : "hostClock");
        auto inner = port(child, reset ? "hostReset" : "hostClock");
        if (!inner) inner = port(child, reset ? "reset" : "clock");
        Type type = reset ? Type(UIntType::get(ctx, 1)) : Type(ClockType::get(ctx));
        if (!outer || !inner || parent.getPortType(*outer) != type ||
            child.getPortType(*inner) != type || parent.getPortDirection(*outer) != Direction::In ||
            child.getPortDirection(*inner) != Direction::In ||
            !direct(parent, instance.getResult(*inner), parent.getArgument(*outer))) return false;
      }
    }
    return true;
  }
  bool forwarded(ArrayRef<InstanceOp> path, StringRef name) {
    for (auto instance : path) {
      auto parent = instance->getParentOfType<FModuleOp>(), child = find(instance.getModuleName());
      auto outer = port(parent, name), inner = port(child, name);
      if (!outer || !inner || parent.getPortType(*outer) != child.getPortType(*inner) ||
          parent.getPortDirection(*outer) != child.getPortDirection(*inner)) return false;
      bool input = parent.getPortDirection(*outer) == Direction::In;
      if (!direct(parent, input ? instance.getResult(*inner) : parent.getArgument(*outer),
                  input ? parent.getArgument(*outer) : instance.getResult(*inner))) return false;
    }
    return true;
  }
  // TracerV's raw stream is forwarded as an aggregate through control/trigger
  // wrappers. A CPU queue changes that path and is deliberately not traversed.
  bool producer(Value value, FModuleOp target, unsigned endpoint, ArrayRef<InstanceOp> expected) {
    SmallVector<Value> seen;
    SmallVector<InstanceOp> path;
    while (value) {
      if (llvm::is_contained(seen, value)) return false;
      seen.push_back(value); Value driver; unsigned drivers = 0;
      for (auto &op : *value.getParentBlock()) if (isa<ConnectOp, StrictConnectOp>(op) &&
          getFieldRefFromValue(op.getOperand(0)) == getFieldRefFromValue(value)) {
        ++drivers; driver = op.getOperand(1);
      }
      if (drivers) {
        if (drivers != 1 || !direct(cast<FModuleOp>(value.getParentBlock()->getParentOp()), value, driver)) return false;
        value = driver; continue;
      }
      auto instance = value.getDefiningOp<InstanceOp>();
      auto module = instance ? find(instance.getModuleName()) : FModuleOp{};
      if (!module) return false;
      unsigned index = cast<OpResult>(value).getResultNumber();
      if (module.getPortDirection(index) != Direction::Out) return false;
      path.push_back(instance);
      if (module == target) return index == endpoint && ArrayRef<InstanceOp>(path) == expected;
      value = module.getArgument(index);
    }
    return false;
  }
};
} // namespace

LogicalResult goldengate::deriveFPGAManagedBridgeSources(CircuitOp circuit,
    SmallVectorImpl<FPGAManagedBridgeSource> &sources, std::string &error,
    StringRef sourceBoundary) {
  auto reject = [&](StringRef why) { error = why.str(); return failure(); };
  Catalog catalog(circuit, sourceBoundary.empty() ? circuit.getName() : sourceBoundary);
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!catalog.top || !raw) return reject("FPGA bridge catalog needs an active top and retained annotations");
  SmallVector<DictionaryAttr> bridges;
  unsigned prints = 0, tracers = 0;
  for (auto attr : raw) {
    auto row = dyn_cast<DictionaryAttr>(attr);
    if (!row) return reject("FPGA bridge catalog requires dictionary annotations");
    if (row.getAs<StringAttr>("class") != AnnotationClasses::BridgeIO) continue;
    auto widget = row.getAs<StringAttr>("widgetClass");
    if (!widget) return reject("FPGA bridge catalog needs each bridge's widget class");
    if (widget == AnnotationClasses::PrintBridgeModule) ++prints;
    else if (widget == "firechip.goldengateimplementations.TracerVBridgeModule") ++tracers;
    else if (widget == "firechip.goldengateimplementations.CospikeBridgeModule") {}
    else if (!nonStreaming(widget.getValue()))
      return reject("FPGA bridge catalog has an unsupported streaming widget or incoming stream: " + widget.getValue().str());
    else continue;
    bridges.push_back(row);
  }
  OpBuilder b(circuit.getContext()); auto bit = UIntType::get(circuit.getContext(), 1);
  auto token = BundleType::get(circuit.getContext(), {{b.getStringAttr("ready"), true, bit},
      {b.getStringAttr("valid"), false, bit}, {b.getStringAttr("bits"), false, UIntType::get(circuit.getContext(), 512)}});
  FModuleOp bound;
  ArrayAttr printBindings;
  SmallVector<FModuleOp> printHosts;
  SmallVector<InstanceOp> printPath;
  if (prints) {
    bound = catalog.find("GGPrintBridgeHostWrapper");
    printBindings = bound ? bound->getAttrOfType<ArrayAttr>("goldengate.printHostBindings") : ArrayAttr{};
    if (!printBindings || printBindings.size() != prints || !catalog.path(bound, printPath) || !catalog.clocks(printPath))
      return reject("FPGA bridge catalog needs one live ordered raw Print registry");
    for (auto attr : printBindings) {
      auto row = dyn_cast<DictionaryAttr>(attr);
      auto name = row ? row.getAs<StringAttr>("hostModule") : StringAttr{};
      auto host = name ? catalog.find(name.getValue()) : FModuleOp{};
      if (!host || host.getNumPorts() != 12) return reject("FPGA bridge catalog cannot consume CPU-buffered Print hosts");
      printHosts.push_back(host);
    }
    std::string decoder;
    if (failed(preparePrintBridgeDecoderHeader(circuit, printHosts, decoder, error))) return failure();
  }
  SmallVector<FPGAManagedBridgeSource> result;
  llvm::StringSet<> portNames, streamNames;
  unsigned printIndex = 0, traceIndex = 0, cospikeIndex = 0;
  for (auto bridge : bridges) {
    auto spelling = bridge.getAs<StringAttr>("target");
    auto target = spelling ? resolveAnnotationTarget(circuit, spelling.getValue(), error) : std::nullopt;
    if (!target || !target->port || target->fieldID != 0)
      return reject("FPGA bridge catalog needs each bound constructor's complete live port");
    auto host = dyn_cast<FModuleOp>(target->module.getOperation());
    if (!host) return reject("FPGA bridge catalog needs a native bound producer module");
    auto widget = bridge.getAs<StringAttr>("widgetClass");
    std::string streamName, portName;
    if (widget == AnnotationClasses::PrintBridgeModule) {
      auto row = cast<DictionaryAttr>(printBindings[printIndex]);
      std::string widgetName = "PrintBridgeModule_" + std::to_string(printIndex);
      auto stream = row.getAs<StringAttr>("streamPort"), control = row.getAs<StringAttr>("controlPort");
      if (host != printHosts[printIndex] || *target->port != 3 || row.getAs<StringAttr>("widgetName") != widgetName ||
          !stream || !control || !catalog.forwarded(printPath, stream.getValue()) || !catalog.forwarded(printPath, control.getValue()))
        return reject("FPGA Print allocation differs from retained constructor order or forwarding");
      auto index = catalog.port(bound, stream.getValue()), ctrl = catalog.port(bound, control.getValue());
      SmallVector<InstanceOp> hostPath;
      if (!index || !ctrl || bound.getPortType(*index) != token || bound.getPortDirection(*index) != Direction::Out ||
          !catalog.path(host, hostPath) || !catalog.clocks(hostPath) || hostPath.empty())
        return reject("FPGA Print stream requires one live typed raw producer");
      auto instance = hostPath.back();
      if (instance->getParentOfType<FModuleOp>() != bound || instance.getName() != widgetName ||
          !catalog.direct(bound, instance.getResult(11), bound.getArgument(*ctrl)))
        return reject("FPGA Print source has an altered local control binding");
      // The Print binding joins FAME tokens but forwards this raw stream with
      // exactly three flat host pins. Verify both payload and backpressure.
      Value external = bound.getArgument(*index);
      auto field = [&](StringRef name) -> Value {
        for (auto f : bound.getOps<SubfieldOp>()) if (f.getInput() == external && f.getFieldName() == name) return f.getResult();
        return {};
      };
      auto ready = field("ready"), valid = field("valid"), bits = field("bits");
      if (!ready || !valid || !bits || !catalog.direct(bound, instance.getResult(8), ready) ||
          !catalog.direct(bound, valid, instance.getResult(9)) || !catalog.direct(bound, bits, instance.getResult(10)))
        return reject("FPGA Print source data/valid/ready is not the raw live producer");
      auto info = host->getAttrOfType<DictionaryAttr>("goldengate.printHost");
      auto width = info ? info.getAs<IntegerAttr>("widthBytes") : IntegerAttr{};
      if (!width || width.getInt() != 64) return reject("FPGA Print source width differs from its declared stream");
      portName = stream.getValue().str(); streamName = StringRef(widgetName).upper() + "_to_cpu_stream"; ++printIndex;
    } else if (widget == "firechip.goldengateimplementations.CospikeBridgeModule") {
      FModuleOp producer;
      if (failed(validateCospikeBridge(circuit, bridge, cospikeIndex, producer, error))) return failure();
      std::string suffix = cospikeIndex ? "_" + std::to_string(cospikeIndex) : "";
      portName = "cospike_stream" + suffix;
      SmallVector<InstanceOp> path;
      auto index = catalog.port(catalog.top, portName);
      if (producer != host || host.getNumPorts() != 4 || host.getPortName(3) != "stream" ||
          host.getPortType(3) != token || host.getPortDirection(3) != Direction::Out ||
          !index || catalog.top.getPortType(*index) != token ||
          catalog.top.getPortDirection(*index) != Direction::Out ||
          !catalog.path(host, path) || !catalog.clocks(path) ||
          !catalog.producer(catalog.top.getArgument(*index), host, 3, path))
        return reject("FPGA Cospike source needs its unique original raw producer before CPU buffering");
      streamName = "COSPIKEBRIDGEMODULE_" + std::to_string(cospikeIndex++) + "_to_cpu_stream";
    } else {
      TracerVConfig config;
      auto key = bridge.getAs<DictionaryAttr>("widgetConstructorKey");
      std::string suffix = traceIndex ? "_" + std::to_string(traceIndex) : "";
      portName = "tracerv_stream" + suffix;
      SmallVector<InstanceOp> path;
      auto index = catalog.port(catalog.top, portName);
      if (!config.parse(key) || host.getNumPorts() != 5 || *target->port != 2 ||
          host->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor") != key ||
          host.getPortName(4) != "stream" || host.getPortType(4) != token ||
          host.getPortDirection(4) != Direction::Out || !index ||
          catalog.top.getPortType(*index) != token || catalog.top.getPortDirection(*index) != Direction::Out ||
          !catalog.path(host, path) || !catalog.clocks(path) ||
          !catalog.producer(catalog.top.getArgument(*index), host, 4, path))
        return reject("FPGA TracerV source requires its unique raw constructor-matched producer before CPU buffering");
      streamName = "TRACERVBRIDGEMODULE_" + std::to_string(traceIndex++) + "_to_cpu_stream";
    }
    auto index = catalog.port(catalog.top, portName);
    if (!index || catalog.top.getPortType(*index) != token || catalog.top.getPortDirection(*index) != Direction::Out ||
        !portNames.insert(portName).second || !streamNames.insert(streamName).second)
      return reject("FPGA bridge catalog has missing, aliased or mistyped stream identities");
    result.push_back({{streamName, 6144, 64}, portName});
  }
  // Extra canonical source/count ports indicate an incomplete constructor list
  // or CPU buffering. Never silently select only the recognized prefix.
  for (auto port : catalog.top.getPorts()) {
    auto name = port.name.getValue();
    bool known = name.starts_with("tracerv_stream") || name.starts_with("cospike_stream") ||
        (name.starts_with("print_") && (name.ends_with("_stream") || name.ends_with("_stream_count")));
    if (known && !portNames.contains(name)) return reject("FPGA bridge catalog found an undeclared or CPU-buffered stream port");
  }
  sources.assign(result.begin(), result.end());
  return success();
}

LogicalResult goldengate::mapFPGAManagedBridgeSources(CircuitOp circuit,
    const FPGAManagedBridgeOptions &options, FModuleOp &host, std::string &error) {
  SmallVector<FPGAManagedBridgeSource> sources;
  if (failed(deriveFPGAManagedBridgeSources(circuit, sources, error))) return failure();
  if (sources.empty()) { host = {}; return success(); }
  FPGAManagedStreamEngineParameters parameters;
  parameters.moduleName = options.engineName;
  parameters.controlAddressBits = options.controlAddressBits;
  parameters.controlIDBits = options.controlIDBits;
  SmallVector<StringRef> ports;
  for (const auto &source : sources) {
    parameters.sources.push_back(source.parameters); ports.push_back(source.portName);
  }
  llvm::StringSet<> originalNames;
  for (auto module : circuit.getOps<FModuleLike>()) originalNames.insert(module.getModuleName());
  OwningOpRef<CircuitOp> staged(cast<CircuitOp>(circuit->clone()));
  FModuleOp engine;
  if (failed(materializeFPGAManagedStreamEngine(*staged, parameters, engine, error)) ||
      failed(attachFPGAManagedStreamEngine(*staged, engine, ports, error)) ||
      failed(attachFPGAManagedStreamFabric(*staged, engine,
          {options.fabricName, unsigned(sources.size()), options.addressBits, options.physicalIDBits}, error))) return failure();
  if (failed(verify(*staged))) {
    error = "Automatic FPGA stream binding produced invalid staged FIRRTL";
    return failure();
  }
  for (auto &op : llvm::make_early_inc_range(staged->getBodyBlock()->getOperations()))
    if (auto module = dyn_cast<FModuleLike>(&op))
      if (!originalNames.contains(module.getModuleName())) op.moveBefore(circuit.getBodyBlock(), circuit.getBodyBlock()->end());
  circuit->setAttr("rawAnnotations", staged->getOperation()->getAttr("rawAnnotations"));
  circuit.setName(staged->getName()); host = engine;
  return success();
}
