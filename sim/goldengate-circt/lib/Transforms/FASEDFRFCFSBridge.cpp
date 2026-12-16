// See LICENSE for license details.
// Oracle: FASEDMemoryTimingModel.scala 348-407; TimingModel.scala;
// AXI4Releaser. The independent model already qualifies all state/reset by
// targetFire. Do not additionally gate combinational valid/ready: the bridge's
// existing five-way token schedule consumes functional egress hValid and
// supplies targetFire.
#include "goldengate/FASEDFRFCFSBridge.h"
#include "goldengate/FASEDFRFCFSTimingModel.h"
#include "goldengate/FASEDLatencyPipeTimingModel.h"
#include "mlir/IR/Builders.h"
#include "goldengate/FASEDGeometry.h"
#include "goldengate/FASEDModelStage.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/OwningOpRef.h"
#include "mlir/IR/Verifier.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/ADT/StringMap.h"
#include <functional>
#include "goldengate/FASEDDRAMProfile.h"
using namespace mlir;
using namespace circt::firrtl;
namespace {
// Construct each dependency cluster in isolation. Legacy materializers use
// their stable names and discover geometry through GGFASEDTokenEngine; give
// them only the selected constructor, then rename every definition and child
// reference together before publishing the cluster. No original operations
// are changed, including for model zero or a late symbol/type failure.
LogicalResult materializeModel(CircuitOp circuit, DictionaryAttr constructor,
                              unsigned index, unsigned count, unsigned flight,
                              FModuleOp &result, std::string &error) {
  auto materialize=[&](CircuitOp c,FModuleOp &m) {
    return goldengate::isFASEDLatencyPipeLLC(c)
      ?goldengate::materializeFASEDLatencyPipeTimingModel(c,flight,true,m,error)
      :goldengate::materializeFASEDFRFCFSTimingModel(c,flight,m,error);
  };
  if (count == 1)return materialize(circuit,result);
  auto *ctx = circuit.getContext();
  OpBuilder b(ctx);
  OwningOpRef<ModuleOp> temporary = ModuleOp::create(circuit.getLoc());
  b.setInsertionPointToStart(temporary->getBody());
  auto isolated = b.create<CircuitOp>(circuit.getLoc(), b.getStringAttr("GGFASEDTimingConstruction"));
  isolated->setAttrs(circuit->getAttrs());
  b.setInsertionPointToStart(isolated.getBodyBlock());
  auto engine = b.create<FModuleOp>(circuit.getLoc(), b.getStringAttr("GGFASEDTokenEngine"),
      ConventionAttr::get(ctx, Convention::Internal), ArrayRef<PortInfo>{});
  engine->setAttr("goldengate.bridgeConstructor", constructor);
  FModuleOp model;
  if (failed(materialize(isolated,model)))
    return failure();
  llvm::StringSet<> occupied;
  for (auto m : circuit.getOps<FModuleLike>()) occupied.insert(m.getModuleName());
  llvm::StringMap<std::string> names;
  for (auto m : isolated.getOps<FModuleOp>()) if (m != engine) {
    auto name = goldengate::indexedFASEDName(m.getName(), index);
    if (!occupied.insert(name).second) {
      error = "FASED DDR timing requires free per-model dependency symbols";
      return failure();
    }
    names[m.getName()] = name;
  }
  for (auto m : isolated.getOps<FModuleOp>()) if (m != engine) {
    auto name = names.lookup(m.getName());
    m->setAttr("sym_name", b.getStringAttr(name));
    m.walk([&](InstanceOp i) { i.setModuleName(names.lookup(i.getModuleName())); });
  }
  isolated.setName(model.getName());
  if (failed(verify(*temporary))) {
    error = "FASED DDR timing dependency cluster is invalid";
    return failure();
  }
  for (auto m : llvm::make_early_inc_range(isolated.getOps<FModuleOp>()))
    if (m != engine) m->moveBefore(circuit.getBodyBlock(), circuit.getBodyBlock()->end());
  result = model;
  return success();
}

LogicalResult attach(CircuitOp circuit, unsigned modelIndex, unsigned modelCount,
                     bool selected, std::string &error) {
  goldengate::FASEDModelStage stage(modelIndex, modelCount, selected, false,
      "FASEDWriteEgressWrapper", "FASEDFRFCFSBridgeWrapper");
  auto modelName = [&](StringRef name) { return stage.name(name); };
  auto geometry = stage.geometry(circuit);
  auto reject = [&](StringRef text) {
    error = text.str();
    return failure();
  };
  if (!stage.accepts(circuit))
    return reject("FRFCFS bridge requires the active write-egress wrapper");
  StringRef wrapperName = stage.wrapper;
  FModuleOp inner, engine;
  llvm::StringSet<> symbols;
  for (auto m : circuit.getOps<FModuleLike>()) {
    if (!symbols.insert(m.getModuleName()).second ||
        m.getModuleName() == wrapperName)
      return reject("FRFCFS bridge requires unique free module symbols");
    if (m.getModuleName() == circuit.getName())
      inner = dyn_cast<FModuleOp>(m.getOperation());
    if (m.getModuleName() == modelName("GGFASEDTokenEngine"))
      engine = dyn_cast<FModuleOp>(m.getOperation());
  }
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  auto base =
      circuit->getAttrOfType<IntegerAttr>("goldengate.fasedBaseCapacity");
  if (!inner || !engine || !raw || !base ||
      isa<BoolAttr>(base) || base.getValue().getBitWidth() > 64 ||
      base.getInt() != goldengate::getFASEDDRAMBaseCapacity(circuit))
    return reject("FRFCFS bridge requires top, mapped constructor, annotations "
                  "and the selected explicit base capacity");
  auto key =
      engine->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor");
  auto edge = goldengate::getFASEDEffectiveEdge(circuit, key);
  auto widths =
      key ? key.getAs<DictionaryAttr>("axi4Widths") : DictionaryAttr();
  auto integer = [&](DictionaryAttr d, StringRef n) -> int64_t {
    auto a = d ? d.getAs<IntegerAttr>(n) : IntegerAttr();
    return a && !isa<BoolAttr>(a) && a.getValue().getBitWidth() <= 64 ? a.getInt() : -1;
  };
  int64_t flight = integer(edge, "maxFlight"), reuse = integer(edge, "idReuse");
  if (!goldengate::validFASEDGeometry(geometry) || flight <= 0 || reuse <= 0 ||
      integer(widths, "addrBits") != geometry.addrBits || integer(widths, "idBits") != geometry.idBits)
    return reject("DDR3 bridge requires valid constructor-sized target AXI "
                  "geometry and IDs");
  auto *ctx = circuit.getContext();
  OpBuilder b(ctx);
  auto loc = circuit.getLoc();
  auto u = [&](unsigned w) { return UIntType::get(ctx, w, false); };
  auto bit = u(1);
  auto bundle = [&](std::initializer_list<BundleType::BundleElement> es) {
    return BundleType::get(ctx, es);
  };
  auto payload = [&](std::initializer_list<std::pair<StringRef, unsigned>> es) {
    SmallVector<BundleType::BundleElement> fields;
    for (auto [n, w] : es)
      fields.push_back({b.getStringAttr(n), false, u(w)});
    return BundleType::get(ctx, fields);
  };
  auto dec = [&](BundleType bits, bool flipped = false) {
    return bundle({{b.getStringAttr("ready"), !flipped, bit},
                   {b.getStringAttr("valid"), flipped, bit},
                   {b.getStringAttr("bits"), flipped, bits}});
  };
  auto address = payload({{"user", 1},
                          {"id", geometry.idBits},
                          {"region", 4},
                          {"qos", 4},
                          {"prot", 3},
                          {"cache", 4},
                          {"lock", 1},
                          {"burst", 2},
                          {"size", 3},
                          {"len", 8},
                          {"addr", geometry.addrBits}});
  auto data = payload({{"user", 1},
                       {"strb", geometry.dataBits / 8},
                       {"id", geometry.idBits},
                       {"last", 1},
                       {"data", geometry.dataBits}});
  auto write = payload({{"user", 1}, {"id", geometry.idBits}, {"resp", 2}});
  auto read = payload({{"user", 1},
                       {"id", geometry.idBits},
                       {"last", 1},
                       {"data", geometry.dataBits},
                       {"resp", 2}});
  auto response = [&](BundleType bits) {
    return bundle({{b.getStringAttr("tReady"), true, bit},
                   {b.getStringAttr("hValid"), false, bit},
                   {b.getStringAttr("tBits"), false, bits}});
  };
  auto valid = bundle({{b.getStringAttr("valid"), false, bit},
                       {b.getStringAttr("bits"), false, u(geometry.idBits)}});
  auto timing = bundle({{b.getStringAttr("aw"), false, dec(address)},
                        {b.getStringAttr("w"), false, dec(data)},
                        {b.getStringAttr("b"), false, dec(write, true)},
                        {b.getStringAttr("ar"), false, dec(address)},
                        {b.getStringAttr("r"), false, dec(read, true)}});
  std::string names[]{"hostClock", modelName("fased_model_reset"),
      modelName("fased_tfire"), modelName("fased_timing"),
      modelName("fased_read_egress_req"), modelName("fased_read_egress_resp"),
      modelName("fased_write_egress_req"), modelName("fased_write_egress_resp")};
  Type types[]{ClockType::get(ctx),
               bit,
               bit,
               timing,
               valid,
               response(read),
               valid,
               response(write)};
  Direction dirs[]{Direction::In,
                   Direction::Out,
                   Direction::Out,
                   Direction::Out,
                   Direction::In,
                   Direction::Out,
                   Direction::In,
                   Direction::Out};
  unsigned indices[8];
  llvm::StringSet<> portNames;
  for (auto [i, p] : llvm::enumerate(inner.getPorts())) {
    if (!portNames.insert(p.name.getValue()).second ||
        (!modelIndex && p.name.getValue().starts_with("fased_frfcfs_")))
      return reject(
          "FRFCFS bridge requires unique ports and free exported boundaries");
  }
  for (unsigned j = 0; j < 8; ++j) {
    std::optional<unsigned> index;
    for (auto [i, p] : llvm::enumerate(inner.getPorts()))
      if (p.name == names[j] && p.type == types[j] && p.direction == dirs[j])
        index = i;
    if (!index)
      return reject("FRFCFS bridge requires exact timing, clock/reset/fire and "
                    "egress boundaries");
    indices[j] = *index;
  }
  bool used = false;
  circuit.walk(
      [&](InstanceOp i) { used |= i.getModuleName() == inner.getName(); });
  if (used)
    return reject("FRFCFS bridge requires an uninstantiated top");
  FModuleOp model;
  if (failed(materializeModel(circuit, key, modelIndex, modelCount,
          std::min<int64_t>(flight, base.getInt()), model, error)))
    return failure();
  llvm::StringSet<> closed;
  for (auto n : {"clock",
                 "reset",
                 "targetFire",
                 "arValid",
                 "arReady",
                 "arId",
                 "arLen",
                 "arAddr",
                 "arBurst",
                 "awValid",
                 "awReady",
                 "awId",
                 "awLen",
                 "awAddr",
                 "awBurst",
                 "wValid",
                 "wReady",
                 "wLast",
                 "rReady",
                 "rValid",
                 "rId",
                 "rLast",
                 "rData",
                 "rResp",
                 "rUser",
                 "bReady",
                 "bValid",
                 "bId",
                 "bResp",
                 "bUser",
                 "egressReadValid",
                 "egressReadId",
                 "egressWriteValid",
                 "egressWriteId",
                 "egressRId",
                 "egressRLast",
                 "egressRData",
                 "egressRResp",
                 "egressRUser",
                 "egressBId",
                 "egressBResp",
                 "egressBUser",
                 "egressRReady",
                 "egressBReady"})
    closed.insert(n);
  SmallVector<PortInfo> ports;
  SmallVector<unsigned> copied, exported;
  for (auto [i, p] : llvm::enumerate(inner.getPorts()))
    if (!llvm::is_contained(ArrayRef<unsigned>(indices + 3, 5), i)) {
      copied.push_back(i);
      ports.push_back(p);
    }
  for (auto [i, p] : llvm::enumerate(model.getPorts()))
    if (!closed.contains(p.getName())) {
      exported.push_back(i);
      auto name = modelName(("fased_frfcfs_" + p.getName()).str());
      if (!portNames.insert(name).second)
        return reject("FASED DDR timing export collides with an existing port");
      ports.push_back({b.getStringAttr(name),
                       p.type,
                       p.direction});
    }
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper = b.create<FModuleOp>(
      loc, b.getStringAttr(wrapperName), inner.getConventionAttr(), ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim = b.create<InstanceOp>(loc, inner, "sim"),
       timingModel = b.create<InstanceOp>(loc, model, "timingModel");
  auto con = [&](Value d, Value s) { b.create<StrictConnectOp>(loc, d, s); };
  auto field = [&](Value v, StringRef n) -> Value {
    return b.create<SubfieldOp>(loc, v, n);
  };
  auto pin = [&](StringRef n) -> Value {
    for (unsigned i = 0; i < model.getNumPorts(); ++i)
      if (model.getPortName(i) == n)
        return timingModel.getResult(i);
    llvm_unreachable("unknown model pin");
  };
  for (auto [j, i] : llvm::enumerate(copied)) {
    auto p = inner.getPortDirection(i);
    auto arg = wrapper.getBodyBlock()->getArgument(j);
    b.create<ConnectOp>(loc,
                        p == Direction::In ? sim.getResult(i) : arg,
                        p == Direction::In ? arg : sim.getResult(i));
  }

  con(pin("clock"),
      wrapper.getBodyBlock()->getArgument(llvm::find(copied, indices[0]) -
                                          copied.begin()));
  con(pin("reset"), sim.getResult(indices[1]));
  con(pin("targetFire"), sim.getResult(indices[2]));
  auto axi = sim.getResult(indices[3]);
  for (auto n : {"ar", "aw"}) {
    auto channel = field(axi, n);
    std::string stem(n);
    con(pin(stem + "Valid"), field(channel, "valid"));
    con(field(channel, "ready"), pin(stem + "Ready"));
    for (auto pair : {std::pair<StringRef, StringRef>{"Id", "id"},
                      {"Len", "len"},
                      {"Addr", "addr"},
                      {"Burst", "burst"}})
      con(pin((stem + pair.first).str()),
          field(field(channel, "bits"), pair.second));
  }
  con(pin("wValid"), field(field(axi, "w"), "valid"));
  con(field(field(axi, "w"), "ready"), pin("wReady"));
  con(pin("wLast"), field(field(field(axi, "w"), "bits"), "last"));
  for (bool isRead : {true, false}) {
    std::string stem = isRead ? "r" : "b",
                egress = isRead ? "egressR" : "egressB";
    auto channel = field(axi, stem);
    con(pin(stem + "Ready"), field(channel, "ready"));
    con(field(channel, "valid"), pin(stem + "Valid"));
    for (auto pair : {std::pair<StringRef, StringRef>{"Id", "id"},
                      {"Resp", "resp"},
                      {"User", "user"}}) {
      con(field(field(channel, "bits"), pair.second),
          pin((stem + pair.first).str()));
      con(pin((egress + pair.first).str()),
          field(field(sim.getResult(indices[isRead ? 5 : 7]), "tBits"),
                pair.second));
    }
    if (isRead)
      for (auto pair : {std::pair<StringRef, StringRef>{"Last", "last"},
                        {"Data", "data"}}) {
        con(field(field(channel, "bits"), pair.second),
            pin((stem + pair.first).str()));
        con(pin((egress + pair.first).str()),
            field(field(sim.getResult(indices[5]), "tBits"), pair.second));
      }
    auto req = sim.getResult(indices[isRead ? 4 : 6]);
    con(field(req, "valid"),
        pin(isRead ? "egressReadValid" : "egressWriteValid"));
    con(field(req, "bits"), pin(isRead ? "egressReadId" : "egressWriteId"));
    con(field(sim.getResult(indices[isRead ? 5 : 7]), "tReady"),
        pin(egress + "Ready"));
  }
  for (auto [j, i] : llvm::enumerate(exported)) {
    auto p = model.getPortDirection(i);
    auto arg = wrapper.getBodyBlock()->getArgument(copied.size() + j);
    b.create<ConnectOp>(
        loc,
        p == Direction::In ? timingModel.getResult(i) : arg,
        p == Direction::In ? arg : timingModel.getResult(i));
  }
  std::string oldPrefix = "~" + circuit.getName().str(),
              newPrefix = "~" + wrapperName.str(),
              modulePrefix = "|" + inner.getName().str() + ">";
  std::function<Attribute(Attribute)> retarget =
      [&](Attribute attr) -> Attribute {
    if (auto s = dyn_cast<StringAttr>(attr)) {
      auto v = s.getValue();
      if (v == oldPrefix)
        return b.getStringAttr(newPrefix);
      if (!v.consume_front(oldPrefix + "|"))
        return attr;
      std::string suffix = "|" + v.str();
      StringRef ref(suffix);
      if (ref.consume_front(modulePrefix)) {
        auto n = ref.take_front(ref.find_first_of(".["));
        for (auto i : copied)
          if (n == inner.getPortName(i)) {
            suffix = "|" + wrapperName.str() + ">" + ref.str();
            break;
          }
      }
      return b.getStringAttr(newPrefix + suffix);
    }
    if (auto a = dyn_cast<ArrayAttr>(attr)) {
      SmallVector<Attribute> values;
      for (auto v : a)
        values.push_back(retarget(v));
      return b.getArrayAttr(values);
    }
    if (auto d = dyn_cast<DictionaryAttr>(attr)) {
      NamedAttrList values;
      for (auto v : d)
        values.set(v.getName(), retarget(v.getValue()));
      return values.getDictionary(ctx);
    }
    return attr;
  };
  SmallVector<Attribute> annotations;
  for (auto a : raw)
    annotations.push_back(retarget(a));
  circuit->setAttr("rawAnnotations", b.getArrayAttr(annotations));
  circuit.setName(wrapperName);
  return success();
}
} // namespace
LogicalResult goldengate::addFASEDFRFCFSBridge(CircuitOp circuit,
                                               std::string &error) {
  unsigned count;
  if (failed(getFASEDModelCount(circuit, count, error))) return failure();
  bool selected = circuit.getName().starts_with("GGSelectedPrint");
  OwningOpRef<CircuitOp> detached = cast<CircuitOp>(circuit->clone());
  for (unsigned i = 0; i < count; ++i)
    if (failed(attach(*detached, i, count, selected, error))) return failure();
  if (failed(verify(*detached))) {
    error = "FRFCFS bridge produced invalid circuit";
    return failure();
  }
  // Only appended modules and circuit metadata change. Preserve all original
  // operations/handles (in particular banks materialized before this pass).
  llvm::StringSet<> originalSymbols;
  for (auto m : circuit.getOps<FModuleLike>())
    originalSymbols.insert(m.getModuleName());
  for (auto &op : llvm::make_early_inc_range(*detached->getBodyBlock())) {
    auto m = dyn_cast<FModuleLike>(&op);
    if (m && !originalSymbols.contains(m.getModuleName()))
      op.moveBefore(circuit.getBodyBlock(), circuit.getBodyBlock()->end());
  }
  circuit->setAttrs((*detached)->getAttrs());
  return success();
}
