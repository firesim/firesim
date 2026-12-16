// See LICENSE for license details.
#include "goldengate/FPGAManagedTracerVHeader.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/BridgeClockInfo.h"
#include "goldengate/FIRRTLModuleEquivalence.h"
#include "goldengate/FPGAManagedControl.h"
#include "goldengate/FPGAManagedControlRouting.h"
#include "goldengate/FPGAManagedStreamEngine.h"
#include "goldengate/RegisterBankAXI.h"
#include "goldengate/TracerVConfig.h"
#include "goldengate/TracerVTokenEngine.h"
#include "circt/Dialect/FIRRTL/FIRRTLUtils.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Verifier.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/Support/raw_ostream.h"
#include <functional>
#include <map>
#include <set>

using namespace mlir;
using namespace circt::firrtl;
namespace {
using Ref = circt::FieldRef;
const char *words[]{"initDone", "traceEnable", "hostTriggerPCStartHigh",
    "hostTriggerPCStartLow", "hostTriggerPCEndHigh", "hostTriggerPCEndLow",
    "hostTriggerCycleCountStartHigh", "hostTriggerCycleCountStartLow",
    "hostTriggerCycleCountEndHigh", "hostTriggerCycleCountEndLow",
    "hostTriggerStartInst", "hostTriggerStartInstMask", "hostTriggerEndInst",
    "hostTriggerEndInstMask", "triggerSelector"};

// Inspect exact ground-field drivers too: a whole-bundle connection must not
// hide a later clock, ready, valid, data or decoded-register override.
struct Routes {
  CircuitOp circuit;
  std::map<std::string, FModuleOp> modules;
  std::map<Operation *, std::map<Ref, SmallVector<Ref>>> drivers;
  Routes(CircuitOp c) : circuit(c) {
    for (auto m : c.getOps<FModuleOp>()) modules[m.getName().str()] = m;
  }
  FModuleOp find(StringRef name) {
    auto it = modules.find(name.str());
    return it == modules.end() ? FModuleOp{} : it->second;
  }
  std::optional<unsigned> port(FModuleOp m, StringRef name) {
    if (m) for (auto [i, p] : llvm::enumerate(m.getPorts())) if (p.name == name) return i;
    return std::nullopt;
  }
  void flatten(Type type, Ref lhs, Ref rhs, bool flip,
      const std::function<void(Ref, Ref)> &visit) {
    if (auto bundle = dyn_cast<BundleType>(type)) {
      for (auto [i, field] : llvm::enumerate(bundle.getElements())) {
        auto id = bundle.getFieldID(i);
        flatten(field.type, lhs.getSubField(id), rhs.getSubField(id), flip ^ field.isFlip, visit);
      }
    } else if (auto vector = dyn_cast<FVectorType>(type)) {
      for (unsigned i = 0; i < vector.getNumElements(); ++i) {
        auto id = vector.getFieldID(i);
        flatten(vector.getElementType(), lhs.getSubField(id), rhs.getSubField(id), flip, visit);
      }
    } else visit(flip ? rhs : lhs, flip ? lhs : rhs);
  }
  void collect(FModuleOp owner) {
    if (drivers.count(owner)) return;
    auto &map = drivers[owner];
    owner.walk([&](Operation *op) {
      if (isa<ConnectOp, StrictConnectOp>(op))
        flatten(op->getOperand(0).getType(), getFieldRefFromValue(op->getOperand(0)),
            getFieldRefFromValue(op->getOperand(1)), false,
            [&](Ref dest, Ref src) { map[dest].push_back(src); });
    });
  }
  Ref driver(FModuleOp owner, Ref dest) {
    collect(owner);
    auto it = drivers[owner].find(dest);
    return it != drivers[owner].end() && it->second.size() == 1 ? it->second.front() : Ref{};
  }
  bool direct(FModuleOp owner, Value dest, Value src) {
    if (!dest || !src || dest.getType() != src.getType()) return false;
    bool valid = true;
    flatten(dest.getType(), getFieldRefFromValue(dest), getFieldRefFromValue(src), false,
        [&](Ref d, Ref s) { valid &= driver(owner, d) == s; });
    return valid;
  }
  bool path(FModuleOp target, SmallVectorImpl<InstanceOp> &out) {
    llvm::StringSet<> active;
    std::map<std::string, unsigned> counts;
    std::map<std::string, SmallVector<InstanceOp>> paths;
    bool cycle = false;
    std::function<unsigned(FModuleOp)> visit = [&](FModuleOp m) {
      auto name = m.getName().str();
      if (counts.count(name)) return counts[name];
      if (!active.insert(name).second) { cycle = true; return 2u; }
      unsigned count = m == target;
      SmallVector<InstanceOp> first;
      for (auto instance : m.getOps<InstanceOp>()) if (auto child = find(instance.getModuleName())) {
        auto n = visit(child);
        if (n && first.empty()) { first.push_back(instance); llvm::append_range(first, paths[child.getName().str()]); }
        count = std::min(2u, count + n);
      }
      active.erase(name); counts[name] = count; paths[name] = std::move(first);
      return count;
    };
    auto top = find(circuit.getName());
    if (!top || !target || visit(top) != 1 || cycle) return false;
    out = paths[top.getName().str()]; return true;
  }
  bool clocks(FModuleOp target) {
    SmallVector<InstanceOp> instances;
    if (!path(target, instances)) return false;
    auto top = find(circuit.getName());
    auto clock = port(top, "hostClock"), reset = port(top, "hostReset");
    if (!clock || !reset) return false;
    Value clk = top.getArgument(*clock), rst = top.getArgument(*reset);
    if (clk.getType() != ClockType::get(circuit.getContext()) ||
        rst.getType() != UIntType::get(circuit.getContext(), 1)) return false;
    for (auto instance : instances) {
      auto child = find(instance.getModuleName());
      auto c = port(child, "hostClock"), r = port(child, "hostReset");
      if (!c) c = port(child, "clock");
      if (!r) r = port(child, "reset");
      auto parent = instance->getParentOfType<FModuleOp>();
      if (!c || !r || child.getPortDirection(*c) != Direction::In ||
          child.getPortDirection(*r) != Direction::In ||
          !direct(parent, instance.getResult(*c), clk) ||
          !direct(parent, instance.getResult(*r), rst)) return false;
      clk = child.getArgument(*c); rst = child.getArgument(*r);
    }
    return true;
  }
  // Follow complete input forwarding to one allocated adapter port.
  bool input(FModuleOp owner, StringRef name, FModuleOp target, unsigned endpoint) {
    auto index = port(owner, name);
    if (!index || owner.getPortDirection(*index) != Direction::In) return false;
    Value value = owner.getArgument(*index);
    std::set<std::pair<Operation *, unsigned>> seen;
    while (value) {
      auto argument = dyn_cast<BlockArgument>(value);
      if (!argument || !seen.emplace(owner, argument.getArgNumber()).second) return false;
      Value dest; unsigned matches = 0;
      owner.walk([&](Operation *op) {
        if (isa<ConnectOp, StrictConnectOp>(op) && getFieldRefFromValue(op->getOperand(1)) == getFieldRefFromValue(value)) {
          dest = op->getOperand(0); ++matches;
        }
      });
      auto result = dyn_cast_or_null<OpResult>(dest);
      auto instance = result ? dyn_cast<InstanceOp>(result.getOwner()) : InstanceOp{};
      auto child = instance ? find(instance.getModuleName()) : FModuleOp{};
      if (matches != 1 || !child || child.getPortDirection(result.getResultNumber()) != Direction::In || !direct(owner, dest, value)) return false;
      if (child == target) return result.getResultNumber() == endpoint;
      owner = child; value = owner.getArgument(result.getResultNumber());
    }
    return false;
  }
  // Follow aggregate output forwarding. An observation ends at the token
  // wrapper's block argument, whose individual lane drivers are checked below.
  Value output(Value value, FModuleOp target = {}, unsigned endpoint = 0) {
    SmallVector<Value> seen;
    while (value) {
      if (llvm::is_contained(seen, value)) return {};
      seen.push_back(value);
      auto owner = cast<FModuleOp>(value.getParentBlock()->getParentOp());
      Value src; unsigned matches = 0;
      owner.walk([&](Operation *op) {
        if (isa<ConnectOp, StrictConnectOp>(op) && getFieldRefFromValue(op->getOperand(0)) == getFieldRefFromValue(value)) {
          src = op->getOperand(1); ++matches;
        }
      });
      if (matches) {
        if (matches != 1 || !direct(owner, value, src)) return {};
        value = src; continue;
      }
      auto instance = value.getDefiningOp<InstanceOp>();
      if (!instance) return !target && isa<BlockArgument>(value) ? value : Value{};
      auto child = find(instance.getModuleName());
      unsigned index = cast<OpResult>(value).getResultNumber();
      if (!child || child.getPortDirection(index) != Direction::Out) return {};
      if (child == target) return index == endpoint ? value : Value{};
      value = child.getArgument(index);
    }
    return {};
  }
};

Ref field(Value value, ArrayRef<StringRef> names) {
  Ref ref = getFieldRefFromValue(value); Type type = value.getType();
  for (auto name : names) {
    auto bundle = dyn_cast<BundleType>(type);
    auto index = bundle ? bundle.getElementIndex(name) : std::nullopt;
    if (!index) return {};
    ref = ref.getSubField(bundle.getFieldID(*index)); type = bundle.getElements()[*index].type;
  }
  return ref;
}
bool observations(Routes &routes, Value aggregate, InstanceOp producer,
                  const goldengate::TracerVConfig &config) {
  auto owner = producer->getParentOfType<FModuleOp>();
  if (aggregate.getParentBlock()->getParentOp() != owner.getOperation()) return false;
  for (unsigned lane = 0; lane < config.retireWidth; ++lane) {
    for (StringRef name : {"valid", "iaddr", "insn"}) {
      auto destination = field(aggregate, {goldengate::TracerVConfig::observation(lane, name)});
      auto source = field(producer.getResult(2), {"hBits", goldengate::TracerVConfig::lane(lane, name)});
      if (!destination.getValue() || !source.getValue()) return false;
      auto actual = routes.driver(owner, destination);
      if (name != "valid") { if (!(actual == source)) return false; continue; }
      auto mask = actual.getValue() && actual.getFieldID() == 0 ? actual.getValue().getDefiningOp<AndPrimOp>() : AndPrimOp{};
      auto reset = mask ? mask.getRhs().getDefiningOp<NotPrimOp>() : NotPrimOp{};
      if (!mask || !reset || !(getFieldRefFromValue(mask.getLhs()) == source) ||
          !(getFieldRefFromValue(reset.getInput()) == field(producer.getResult(2), {"hBits", "tiletrace_reset"}))) return false;
    }
  }
  return true;
}

LogicalResult controlDefinitions(CircuitOp c, FModuleOp bank, FModuleOp adapter,
    DictionaryAttr key, unsigned addressBits, unsigned idBits, std::string &error) {
  OwningOpRef<FModuleOp> expected;
  if (failed(goldengate::buildTracerVTriggerBank(*c.getContext(), c.getLoc(), key, bank.getName(), expected, error))) return failure();
  if (!goldengate::haveEquivalentFIRRTLModuleDefinitions(bank, *expected)) {
    error = "FPGA TracerV trigger/register definition differs from its complete implemented ABI"; return failure();
  }
  OpBuilder b(c.getContext()); OwningOpRef<ModuleOp> root = ModuleOp::create(c.getLoc());
  b.setInsertionPointToStart(root->getBody()); auto scope = b.create<CircuitOp>(c.getLoc(), b.getStringAttr("TraceDriverSeed"));
  scope->setAttr("rawAnnotations", b.getArrayAttr({})); b.setInsertionPointToEnd(scope.getBodyBlock());
  b.create<FModuleOp>(c.getLoc(), b.getStringAttr("TraceDriverSeed"), ConventionAttr::get(c.getContext(), Convention::Internal), ArrayRef<PortInfo>{});
  auto copy = *expected; copy.setName("TraceDriverBank");
  SmallVector<Attribute> names(copy.getPortNames().begin(), copy.getPortNames().end());
  names[0] = b.getStringAttr("hostClock"); names[1] = b.getStringAttr("hostReset"); copy->setAttr("portNames", b.getArrayAttr(names));
  scope.getBodyBlock()->push_back(expected.release());
  FModuleOp host;
  if (failed(goldengate::materializeRegisterBankAXI(scope, copy, addressBits, idBits,
          "TraceDriverControlHost", adapter.getName(), host, error))) return failure();
  FModuleOp expectedAdapter;
  for (auto m : scope.getOps<FModuleOp>()) if (m.getName() == adapter.getName()) expectedAdapter = m;
  if (failed(verify(*root)) || !expectedAdapter || !goldengate::haveEquivalentFIRRTLModuleDefinitions(adapter, expectedAdapter)) {
    error = "FPGA TracerV MCR transport differs from its complete implemented definition"; return failure();
  }
  return success();
}
void escaped(llvm::raw_ostream &out, StringRef text) {
  for (unsigned char ch : text) {
    if (ch == '"' || ch == '\\') out << '\\' << char(ch);
    else if (ch >= 32 && ch < 127) out << char(ch);
    else out << '\\' << char('0' + ((ch >> 6) & 7)) << char('0' + ((ch >> 3) & 7)) << char('0' + (ch & 7));
  }
}
} // namespace

LogicalResult goldengate::prepareFPGAManagedTracerVHeader(CircuitOp c,
    FModuleOp wrapper, FModuleOp engine, std::string &header, std::string &error) {
  auto reject = [&](StringRef why) { error = why.str(); return failure(); };
  if (failed(validateFPGAManagedControlRouting(c, wrapper, false, error))) return failure();
  FPGAManagedStreamEngineParameters streams;
  if (failed(validateFPGAManagedStreamEngineBinding(c, engine, streams, error))) return failure();
  if (streams.peerToPeer) return reject("ordinary FPGA TracerV drivers cannot consume peer engine indices");
  SmallVector<ControlMMIOWidget> widgets; SmallVector<ControlMMIORegion> regions;
  if (failed(allocateFPGAManagedControlMMIORegions(c, engine, streams.controlAddressBits, widgets, regions, error))) return failure();
  Routes routes(c);
  auto info = wrapper->getAttrOfType<DictionaryAttr>("goldengate.fpgaManagedControlRouting");
  auto source = routes.find(info.getAs<StringAttr>("sourceModule").getValue());
  auto router = routes.find(info.getAs<StringAttr>("routerModule").getValue());
  auto bindings = info.getAs<ArrayAttr>("bindings");
  FPGAManagedControlRouterOptions options; SmallVector<ControlMMIORegion> actual;
  if (failed(validateFPGAManagedControlRouter(c, router, options, actual, error))) return failure();
  if (options.addressBits != streams.controlAddressBits || options.idBits != streams.controlIDBits || actual.size() != regions.size())
    return reject("FPGA TracerV driver router geometry differs from engine or allocation");
  for (unsigned i = 0; i < regions.size(); ++i)
    if (actual[i].name != regions[i].name || actual[i].start != regions[i].start || actual[i].size != regions[i].size)
      return reject("FPGA TracerV driver router regions differ from complete allocation");

  struct Plan { unsigned index, stream, ipc; uint64_t base; DictionaryAttr clock; };
  SmallVector<Plan> plans;
  auto raw = c->getAttrOfType<ArrayAttr>("rawAnnotations");
  for (auto attr : raw) {
    auto bridge = dyn_cast<DictionaryAttr>(attr);
    if (!bridge || bridge.getAs<StringAttr>("class") != AnnotationClasses::BridgeIO ||
        bridge.getAs<StringAttr>("widgetClass") != "firechip.goldengateimplementations.TracerVBridgeModule") continue;
    unsigned index = plans.size(); std::string suffix = index ? "_" + std::to_string(index) : "";
    auto resolved = resolveBridgeClockInfo(c, bridge, error);
    if (!resolved) return failure();
    auto producer = dyn_cast<FModuleOp>(resolved->module.getOperation());
    auto bank = routes.find("GGTracerVTriggerConfig" + suffix), adapter = routes.find("GGTracerVMCRFile" + suffix);
    auto key = bridge.getAs<DictionaryAttr>("widgetConstructorKey"); TracerVConfig config;
    if (!producer || !bank || !adapter || !config.parse(key) || resolved->port != 2 || resolved->fieldID != 0 ||
        producer.getName() != "GGTracerVTokenEngine" + suffix || producer->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor") != key)
      return reject("FPGA TracerV driver needs constructor-ordered native producer and trigger-bank identities");
    if (failed(controlDefinitions(c, bank, adapter, key, streams.controlAddressBits, streams.controlIDBits, error))) return failure();
    SmallVector<InstanceOp> bankPath, adapterPath, producerPath;
    if (!routes.path(bank, bankPath) || bankPath.empty() || !routes.path(adapter, adapterPath) || adapterPath.empty() ||
        !routes.path(producer, producerPath) || producerPath.empty() || !routes.clocks(bank) || !routes.clocks(adapter) || !routes.clocks(producer))
      return reject("FPGA TracerV driver needs unique live producer/bank paths and unchanged host clocks/resets");
    auto widgetName = "TracerVBridgeModule_" + std::to_string(index);
    auto region = llvm::find_if(regions, [&](auto r) { return r.name == widgetName; });
    if (region == regions.end() || region->size < 60) return reject("FPGA TracerV driver has no complete allocated trigger region");
    unsigned slave = region - regions.begin(), matches = 0;
    for (auto attr : bindings) {
      auto row = cast<DictionaryAttr>(attr);
      if (row.getAs<StringAttr>("name") != widgetName) continue;
      auto port = row.getAs<StringAttr>("port");
      if (!port || row.getAs<IntegerAttr>("slave").getInt() != slave ||
          !routes.input(source, port.getValue(), adapter, 2))
        return reject("FPGA TracerV allocated control port does not reach its actual MCR adapter");
      ++matches;
    }
    if (matches != 1) return reject("FPGA TracerV allocated bank remains unbound");
    if (!routes.output(adapterPath.back().getResult(3), bank, 4) ||
        !routes.output(bankPath.back().getResult(3), producer, 3))
      return reject("FPGA TracerV decoded bank or engine trigger control is not connected to its actual owner");
    auto observation = routes.output(bankPath.back().getResult(2));
    if (!observation || observation.getType() != bank.getPortType(2) || !observations(routes, observation, producerPath.back(), config))
      return reject("FPGA TracerV trigger observations differ from its constructor-selected masked lanes");
    std::string streamName = StringRef(widgetName).upper() + "_to_cpu_stream";
    std::optional<unsigned> stream;
    for (auto [i, s] : llvm::enumerate(streams.sources)) if (s.name == streamName) {
      if (stream || s.depth != 6144 || s.widthBytes != 64) return reject("FPGA TracerV stream allocation differs from its driver");
      stream = i;
    }
    if (!stream) return reject("FPGA TracerV producer is absent from the actual engine allocation");
    plans.push_back({index, *stream, config.retireWidth, region->start, bridge.getAs<DictionaryAttr>("clockInfo")});
  }
  if (plans.empty()) return reject("FPGA TracerV headers need at least one complete live constructor");
  std::string text; llvm::raw_string_ostream out(text);
  out << "// Allocated ordinary FPGA-managed TracerV bridges.\n#ifdef GET_INCLUDES\n#include <cstddef>\n#include <cstdint>\n#include \"bridges/tracerv.h\"\n#endif // GET_INCLUDES\n#ifdef GET_SUBSTRUCT_CHECKS\n";
  for (auto [i, word] : llvm::enumerate(words))
    out << "static_assert(offsetof(TRACERVBRIDGEMODULE_struct, " << word << ") == " << i << " * sizeof(uint64_t), \"invalid " << word << "\");\n";
  out << "static_assert(sizeof(TRACERVBRIDGEMODULE_struct) == 15 * sizeof(uint64_t), \"invalid structure\");\n#endif // GET_SUBSTRUCT_CHECKS\n#ifdef GET_BRIDGE_CONSTRUCTOR\n";
  for (auto plan : plans) {
    out << "registry.add_widget(new tracerv_t(simif, *registry.get_stream_engine(), TRACERVBRIDGEMODULE_struct{\n";
    for (auto [i, word] : llvm::enumerate(words)) out << "  /* " << word << " */ " << plan.base + 4*i << "ULL,\n";
    out << "}, " << plan.index << ", args, " << plan.stream << ", 6144, " << plan.ipc << "U, ClockInfo{\"";
    escaped(out, plan.clock.getAs<StringAttr>("name").getValue());
    out << "\", " << plan.clock.getAs<IntegerAttr>("multiplier").getInt() << "U, " << plan.clock.getAs<IntegerAttr>("divisor").getInt() << "U}));\n";
  }
  out << "#endif // GET_BRIDGE_CONSTRUCTOR\n"; out.flush(); header = std::move(text); return success();
}
