// See LICENSE for license details.
// TracerVBridge.scala: MMIO configuration and host-cycle trigger state.
#include "goldengate/TracerVTokenEngine.h"
#include "goldengate/TracerVConfig.h"
#include "goldengate/TargetUtils.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/OperationSupport.h"
#include "mlir/IR/OwningOpRef.h"
#include <functional>
using namespace mlir;
using namespace circt::firrtl;

LogicalResult goldengate::buildTracerVTriggerBank(MLIRContext &context, Location loc,
    DictionaryAttr key, StringRef name, OwningOpRef<FModuleOp> &result,
    std::string &error) {
  TracerVConfig spec;
  if (name.empty() || name.contains('\0') || !spec.parse(key)) {
    error = "TracerV bank needs a nonempty name and a supported trace constructor";
    return failure();
  }
  auto *ctx = &context; OpBuilder b(ctx);
  auto uint = [&](unsigned width) { return UIntType::get(ctx, width, false); };
  auto bit = uint(1);
  SmallVector<BundleType::BundleElement> observations;
  for (unsigned lane = 0; lane < spec.retireWidth; ++lane)
    for (auto field : {std::pair<StringRef, unsigned>{"valid", 1}, {"iaddr", spec.iaddrWidth}, {"insn", spec.insnWidth}})
      observations.push_back({b.getStringAttr(TracerVConfig::observation(lane, field.first)), false, uint(field.second)});
  auto trace = BundleType::get(ctx, observations);
  auto control = BundleType::get(ctx, {{b.getStringAttr("initDone"), true, bit},
      {b.getStringAttr("traceEnable"), true, bit}, {b.getStringAttr("trigger"), true, bit},
      {b.getStringAttr("tCycle"), false, uint(64)}});
  auto word = BundleType::get(ctx, {{b.getStringAttr("ready"), true, bit},
      {b.getStringAttr("valid"), false, bit}, {b.getStringAttr("bits"), false, uint(32)}});
  auto words = FVectorType::get(word, 15);
  auto mcr = BundleType::get(ctx, {{b.getStringAttr("read"), false, words},
      {b.getStringAttr("write"), true, words}, {b.getStringAttr("wstrb"), true, uint(4)}});
  auto field = [&](Value value, StringRef name) -> Value { return b.create<SubfieldOp>(loc, value, name); };
  auto connect = [&](Value dest, Value src) { b.create<StrictConnectOp>(loc, dest, src); };
  SmallVector<PortInfo> bankPorts{{b.getStringAttr("clock"), ClockType::get(ctx), Direction::In},
      {b.getStringAttr("reset"), bit, Direction::In}, {b.getStringAttr("trace"), trace, Direction::In},
      {b.getStringAttr("control"), control, Direction::In}, {b.getStringAttr("mcr"), mcr, Direction::Out}};
  auto bank = b.create<FModuleOp>(loc, b.getStringAttr(name), ConventionAttr::get(ctx, Convention::Internal), bankPorts);
  bank->setAttr("goldengate.bridgeConstructor", key);
  const llvm::StringRef names[]{"initDone", "traceEnable", "hostTriggerPCStartHigh", "hostTriggerPCStartLow",
      "hostTriggerPCEndHigh", "hostTriggerPCEndLow", "hostTriggerCycleCountStartHigh", "hostTriggerCycleCountStartLow",
      "hostTriggerCycleCountEndHigh", "hostTriggerCycleCountEndLow", "hostTriggerStartInst", "hostTriggerStartInstMask",
      "hostTriggerEndInst", "hostTriggerEndInstMask", "triggerSelector"};
  unsigned pcBits=spec.iaddrWidth,insnBits=spec.insnWidth;
  unsigned pcHighBits=pcBits>32?pcBits-32:0,pcLowBits=std::min(pcBits,32u);
  const unsigned widths[]{1, 1, pcHighBits, pcLowBits, pcHighBits, pcLowBits, 32, 32, 32, 32,
                          insnBits, insnBits, insnBits, insnBits, 32};
  SmallVector<Attribute> registers;
  for (unsigned i = 0; i < 15; ++i)
    registers.push_back(b.getDictionaryAttr({b.getNamedAttr("name", b.getStringAttr(names[i])),
        b.getNamedAttr("offset", b.getI32IntegerAttr(4 * i)), b.getNamedAttr("readable", b.getBoolAttr(i < 2)),
        b.getNamedAttr("writeable", b.getBoolAttr(true))}));
  bank->setAttr("goldengate.mmioRegisters", b.getArrayAttr(registers));
  b.setInsertionPointToStart(bank.getBodyBlock());
  auto arg = [&](unsigned i) { return bank.getBodyBlock()->getArgument(i); };
  auto constant = [&](unsigned w, uint64_t value) -> Value { return b.create<ConstantOp>(loc, uint(w), APInt(w, value)); };
  auto slot = [&](llvm::StringRef group, unsigned i) -> Value { return b.create<SubindexOp>(loc, field(arg(4), group), i); };
  auto mux = [&](Value pred, Value yes, Value no) -> Value { return b.create<MuxPrimOp>(loc, pred, yes, no); };
  auto both = [&](Value a, Value c) -> Value { return b.create<AndPrimOp>(loc, a, c); };
  auto eq = [&](Value a, Value c) -> Value { return b.create<EQPrimOp>(loc, a, c); };
  auto reg = [&](llvm::StringRef name, unsigned w, uint64_t initial = 0) -> Value {
    return b.create<RegResetOp>(loc, uint(w), arg(0), arg(1), constant(w, initial), name).getResult();
  };
  SmallVector<Value> config;
  Value enabled = b.create<NotPrimOp>(loc, arg(1)), one = constant(1, 1), zeroWord = constant(32, 0);
  for (unsigned i = 0; i < 15; ++i) {
    Value r = reg(names[i], widths[i], i == 1 ? 1 : 0), write = slot("write", i), read = slot("read", i);
    Value data;
    if (!widths[i]) data=b.create<TailPrimOp>(loc,field(write,"bits"),32);
    else if (widths[i]>32) data=b.create<PadPrimOp>(loc,field(write,"bits"),widths[i]);
    else data=b.create<BitsPrimOp>(loc,field(write,"bits"),widths[i]-1,0);
    connect(r, mux(field(write, "valid"), data, r)); config.push_back(r);
    connect(field(read, "bits"), i < 2 ? b.create<PadPrimOp>(loc, r, 32).getResult() : zeroWord);
    connect(field(read, "valid"), one); connect(field(write, "ready"), one);
    if (i >= 2) b.create<AssertOp>(loc, arg(0), b.create<NotPrimOp>(loc, field(read, "ready")), enabled,
        "TracerV trigger register is write only", ValueRange{}, "");
  }
  Value pcStart = reg("triggerPCStart", pcBits), pcEnd = reg("triggerPCEnd", pcBits);
  Value cycleStart = reg("triggerCycleCountStart", 64), cycleEnd = reg("triggerCycleCountEnd", 64);
  connect(pcStart, b.create<CatPrimOp>(loc, config[2], config[3]));
  connect(pcEnd, b.create<CatPrimOp>(loc, config[4], config[5]));
  connect(cycleStart, b.create<CatPrimOp>(loc, config[6], config[7]));
  connect(cycleEnd, b.create<CatPrimOp>(loc, config[8], config[9]));
  Value cycleVal=reg("triggerCycleCountVal",1);
  connect(cycleVal,both(b.create<GEQPrimOp>(loc,field(arg(3),"tCycle"),cycleStart),
      b.create<LEQPrimOp>(loc,field(arg(3),"tCycle"),cycleEnd)));
  Value pcVal=constant(1,0),insnVal=constant(1,0);
  for(unsigned lane=0;lane<spec.retireWidth;++lane) {
    auto observe=[&](StringRef n){return field(arg(2),TracerVConfig::observation(lane,n));};
    Value lanePC=reg("triggerPCValVec_"+std::to_string(lane),1);
    Value laneInsn=reg("triggerInstValVec_"+std::to_string(lane),1);
    Value pc=observe("iaddr"),valid=observe("valid");
    // Each retirement lane owns trigger history. Start has priority over end.
    connect(lanePC,mux(valid,mux(eq(pcStart,pc),one,
        mux(both(eq(pcEnd,pc),lanePC),constant(1,0),lanePC)),lanePC));
    auto insnMatch=[&](unsigned pattern,unsigned mask)->Value {
      Value diff=b.create<XorPrimOp>(loc,config[pattern],observe("insn"));
      return eq(both(diff,config[mask]),insnBits==32?zeroWord:constant(insnBits,0));
    };
    connect(laneInsn,mux(valid,mux(insnMatch(10,11),one,
        mux(insnMatch(12,13),constant(1,0),laneInsn)),laneInsn));
    pcVal=b.create<OrPrimOp>(loc,pcVal,lanePC);
    insnVal=b.create<OrPrimOp>(loc,insnVal,laneInsn);
  }
  Value trigger = constant(1, 0);
  Value selections[]{one, cycleVal, pcVal, insnVal};
  for (int i = 3; i >= 0; --i) trigger = mux(eq(config[14], constant(32, i)), selections[i], trigger);
  connect(field(arg(3), "initDone"), config[0]); connect(field(arg(3), "traceEnable"), config[1]);
  connect(field(arg(3), "trigger"), trigger);

  result = OwningOpRef<FModuleOp>(bank);
  return success();
}

LogicalResult goldengate::addTracerVTriggerConfig(CircuitOp circuit, std::string &error) {
  constexpr llvm::StringLiteral bankName = "GGTracerVTriggerConfig";
  constexpr llvm::StringLiteral wrapperName = "GGTracerVTriggerWrapper";
  auto reject = [&](llvm::StringRef why) { error = why.str(); return failure(); };
  if (circuit.getName() != "GGTracerVTokenWrapper")
    return reject("TracerV trigger configuration requires the active token wrapper");
  FModuleOp inner;
  for (auto m : circuit.getOps<FModuleLike>()) {
    if (m.getName() == wrapperName)
      return reject("TracerV trigger wrapper already exists");
    if (m.getName() == circuit.getName()) inner = dyn_cast<FModuleOp>(m.getOperation());
  }
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!inner || !raw) return reject("TracerV trigger configuration needs the native engine and retained annotations");
  struct BridgePlan {
    DictionaryAttr key;
    TracerVConfig config;
    BundleType trace;
    FModuleOp engine, bank;
    FModuleLike existingBank;
    InstanceOp tracer;
    unsigned controlPort = 0, observationPort = 0;
    std::string bankName, controlName, observationName, mcrName, instanceName;
  };
  SmallVector<BridgePlan, 0> plans;
  for (auto attr : raw) {
    auto annotation = dyn_cast<DictionaryAttr>(attr);
    if (!annotation || annotation.getAs<StringAttr>("class") != "firesim.lib.bridgeutils.BridgeIOAnnotation" ||
        annotation.getAs<StringAttr>("widgetClass") != "firechip.goldengateimplementations.TracerVBridgeModule")
      continue;
    auto target = annotation.getAs<StringAttr>("target");
    auto resolved = target ? resolveAnnotationTarget(circuit, target.getValue(), error) : std::nullopt;
    if (!resolved || resolved->port != 2 || resolved->groundPortName != "hPort" ||
        !isa<FModuleOp>(resolved->module.getOperation()))
      return reject("TracerV trigger configuration needs a native engine HostPort target");
    BridgePlan plan;
    plan.engine = cast<FModuleOp>(resolved->module.getOperation());
    for (auto &prior : plans) if (prior.engine == plan.engine)
      return reject("TracerV trigger configurations cannot share an engine");
    plan.key = annotation.getAs<DictionaryAttr>("widgetConstructorKey");
    if (!plan.key || plan.key != plan.engine->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor"))
      return reject("TracerV trigger constructor differs from its engine");
    std::string suffix = plans.empty() ? "" : "_" + std::to_string(plans.size());
    plan.bankName = bankName.str() + suffix;
    plan.controlName = "tracerv_control" + suffix;
    plan.observationName = "tracerv_trace" + suffix;
    plan.mcrName = "tracerv_mcr" + suffix;
    plan.instanceName = "tracervRegisters" + suffix;
    plans.push_back(std::move(plan));
  }
  if (plans.empty()) return reject("TracerV trigger configuration needs a TracerVBridgeModule constructor");
  auto *ctx = circuit.getContext(); OpBuilder b(ctx); auto loc = circuit.getLoc();
  auto uint = [&](unsigned w) { return UIntType::get(ctx, w, false); };
  auto bit = uint(1);
  auto control = BundleType::get(ctx, {{b.getStringAttr("initDone"), true, bit},
      {b.getStringAttr("traceEnable"), true, bit}, {b.getStringAttr("trigger"), true, bit},
      {b.getStringAttr("tCycle"), false, uint(64)}});
  std::optional<unsigned> clock, reset;
  for (auto [i, p] : llvm::enumerate(inner.getPorts())) {
    if (p.name == "hostClock" && p.direction == Direction::In && isa<ClockType>(p.type)) clock = i;
    if (p.name == "hostReset" && p.direction == Direction::In && p.type == bit) reset = i;
  }
  if (!clock || !reset) return reject("TracerV trigger configuration needs host clock and reset");
  for (auto &plan : plans) {
    auto key = plan.key;
    if(!plan.config.parse(key))return reject("unsupported TracerV trigger constructor");
    SmallVector<BundleType::BundleElement> observations;
    for(unsigned lane=0;lane<plan.config.retireWidth;++lane)
      for(auto f:{std::pair<StringRef,unsigned>{"valid",1},{"iaddr",plan.config.iaddrWidth},{"insn",plan.config.insnWidth}})
        observations.push_back({b.getStringAttr(TracerVConfig::observation(lane,f.first)),false,uint(f.second)});
    plan.trace=BundleType::get(ctx,observations);
    std::optional<unsigned> controlPort;
    for (auto [i, p] : llvm::enumerate(inner.getPorts())) {
      if (p.name == plan.mcrName || p.name == plan.observationName)
        return reject("TracerV trigger boundary already exists");
      if (p.name == plan.controlName && p.direction == Direction::Out && p.type == control) controlPort = i;
    }
    if (!controlPort)
      return reject("TracerV trigger configuration requires the exact engine control boundary");
    plan.controlPort = *controlPort;
    auto engine = plan.engine;
    if (engine.getNumPorts() != 5 || engine.getPortType(3) != control || engine.getPortDirection(3) != Direction::Out)
      return reject("TracerV token engine has an incompatible control port");
    auto hPort = engine.getNumPorts() == 5 ? dyn_cast<BundleType>(engine.getPortType(2)) : BundleType();
    auto hb = hPort && hPort.getElement("hBits") ? dyn_cast<BundleType>(hPort.getElement("hBits")->type) : BundleType();
    if (!hb) return reject("TracerV token engine has no trace payload");
    for(unsigned i=0;i<plan.config.names.size();++i) {
      auto f=hb.getElement(plan.config.names[i]);
      if(!f || f->isFlip!=(i>=plan.config.inputs()) || f->type!=uint(plan.config.widths[i]))
        return reject("TracerV observation needs the constructor-selected trace fields");
    }
    unsigned instances = 0;
    for (auto i : inner.getOps<InstanceOp>()) if (i.getModuleName() == engine.getName()) { plan.tracer = i; ++instances; }
    if (instances != 1) return reject("TracerV trigger mapping needs a unique engine in an uninstantiated top");
    // Bind the constructor-selected engine to its own existing control port.
    bool connected = false;
    for (auto op : inner.getOps<ConnectOp>())
      connected |= op.getDest() == inner.getBodyBlock()->getArgument(*controlPort) &&
                   op.getSrc() == plan.tracer.getResult(3);
    if (!connected) return reject("TracerV trigger control is connected to another engine");
    for (auto m : circuit.getOps<FModuleLike>()) if (m.getName() == plan.bankName) plan.existingBank = m;
  }
  bool used = false;
  circuit.walk([&](InstanceOp i) { used |= i.getModuleName() == inner.getName(); });
  if (used) return reject("TracerV trigger mapping needs a unique engine in an uninstantiated top");

  auto field = [&](Value v, llvm::StringRef n) -> Value { return b.create<SubfieldOp>(loc, v, n); };
  auto connect = [&](Value dest, Value src) { b.create<StrictConnectOp>(loc, dest, src); };
  auto word = BundleType::get(ctx, {{b.getStringAttr("ready"), true, bit},
      {b.getStringAttr("valid"), false, bit}, {b.getStringAttr("bits"), false, uint(32)}});
  auto words = FVectorType::get(word, 15);
  auto mcr = BundleType::get(ctx, {{b.getStringAttr("read"), false, words},
      {b.getStringAttr("write"), true, words}, {b.getStringAttr("wstrb"), true, uint(4)}});
  SmallVector<OwningOpRef<FModuleOp>> stagedBanks;
  for (auto &plan : plans) {
    auto key = plan.key;
    // Generate the canonical bank privately. A catalog definition may be reused
    // only when ports, metadata and all hardware operations match, not by name.
    b.clearInsertionPoint();
    OwningOpRef<FModuleOp> definition;
    if (failed(buildTracerVTriggerBank(*ctx, loc, key, plan.bankName, definition, error))) return failure();
    auto bank = *definition;
    stagedBanks.emplace_back(std::move(definition));

    auto existingBank = plan.existingBank;
    if (existingBank) {
      if (!isa<FModuleOp>(existingBank.getOperation()))
        return reject("existing TracerV trigger bank is not a native module");
      bank.setPortLocationsAttr(existingBank.getPortLocationsAttr());
      // CIRCT's textual parser supplies an empty parameters attribute that the
      // native builder omits. Normalize this empty default only; nonempty
      // parameters, annotations and all hardware must still compare exactly.
      if (auto parameters = existingBank->getAttrOfType<ArrayAttr>("parameters"); parameters && parameters.empty())
        bank->setAttr("parameters", parameters);
      if (!OperationEquivalence::isEquivalentTo(bank, existingBank,
              OperationEquivalence::IgnoreLocations))
        return reject("existing TracerV trigger bank differs from native configuration");
      bank = cast<FModuleOp>(existingBank.getOperation());
    }
    plan.bank = bank;

  }
  // Commit only after every bank, including the last catalog entry, passes.
  for (auto [i, plan] : llvm::enumerate(plans)) if (!plan.existingBank)
    circuit.getBodyBlock()->push_back(stagedBanks[i].release());

  // All unsupported boundaries reject before mutation. Observe the masked trace
  // independently of HostPort fire: the Scala PC/insn state runs on host clocks.
  for (auto &plan : plans) {
    plan.observationPort = inner.getNumPorts();
    inner.insertPorts({{plan.observationPort, PortInfo(b.getStringAttr(plan.observationName), plan.trace, Direction::Out)}});
    b.setInsertionPointToEnd(inner.getBodyBlock());
    Value payload = field(plan.tracer.getResult(2), "hBits");
    Value observation = inner.getBodyBlock()->getArgument(plan.observationPort);
    for(unsigned lane=0;lane<plan.config.retireWidth;++lane) {
      auto observe=[&](StringRef n){return field(observation,TracerVConfig::observation(lane,n));};
      auto source=[&](StringRef n){return field(payload,TracerVConfig::lane(lane,n));};
      connect(observe("valid"),b.create<AndPrimOp>(loc,source("valid"),b.create<NotPrimOp>(loc,field(payload,"tiletrace_reset"))));
      connect(observe("iaddr"),source("iaddr"));connect(observe("insn"),source("insn"));
    }
  }

  SmallVector<PortInfo> ports; SmallVector<unsigned> copied;
  for (auto [i, p] : llvm::enumerate(inner.getPorts())) {
    bool consumed = llvm::any_of(plans, [&](const BridgePlan &plan) {
      return i == plan.controlPort || i == plan.observationPort;
    });
    if (!consumed) { copied.push_back(i); ports.push_back(p); }
  }
  for (auto &plan : plans) ports.push_back({b.getStringAttr(plan.mcrName), mcr, Direction::Out});
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper = b.create<FModuleOp>(loc, b.getStringAttr(wrapperName), inner.getConventionAttr(), ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim = b.create<InstanceOp>(loc, inner, "sim");
  SmallVector<InstanceOp> configs;
  for (auto &plan : plans) configs.push_back(b.create<InstanceOp>(loc, plan.bank, plan.instanceName));
  auto outer = [&](unsigned i) { return wrapper.getBodyBlock()->getArgument(llvm::find(copied, i) - copied.begin()); };
  for (auto [j, i] : llvm::enumerate(copied)) {
    auto p = inner.getPortDirection(i); Value external = wrapper.getBodyBlock()->getArgument(j);
    b.create<ConnectOp>(loc, p == Direction::In ? sim.getResult(i) : external,
                             p == Direction::In ? external : sim.getResult(i));
  }
  for (auto [i, plan] : llvm::enumerate(plans)) {
    auto config = configs[i];
    connect(config.getResult(0), outer(*clock)); connect(config.getResult(1), outer(*reset));
    b.create<ConnectOp>(loc, config.getResult(2), sim.getResult(plan.observationPort));
    b.create<ConnectOp>(loc, config.getResult(3), sim.getResult(plan.controlPort));
    b.create<ConnectOp>(loc, wrapper.getBodyBlock()->getArgument(copied.size() + i), config.getResult(4));
  }

  std::string oldPrefix = "~" + circuit.getName().str(), newPrefix = "~" + wrapperName.str();
  std::string modulePrefix = "|" + inner.getName().str() + ">";
  std::function<Attribute(Attribute)> retarget = [&](Attribute a) -> Attribute {
    if (auto s = dyn_cast<StringAttr>(a)) {
      auto v = s.getValue();
      if (v == oldPrefix) return b.getStringAttr(newPrefix);
      if (!v.consume_front(oldPrefix + "|")) return a;
      std::string suffix = "|" + v.str(); llvm::StringRef ref(suffix);
      if (ref.consume_front(modulePrefix)) {
        auto local = ref.take_front(ref.find_first_of(".["));
        for (auto i : copied) if (local == inner.getPortName(i)) {
          suffix.replace(0, modulePrefix.size(), "|" + wrapperName.str() + ">"); break;
        }
      }
      return b.getStringAttr(newPrefix + suffix);
    }
    if (auto arr = dyn_cast<ArrayAttr>(a)) { SmallVector<Attribute> vs; for (auto v : arr) vs.push_back(retarget(v)); return b.getArrayAttr(vs); }
    if (auto d = dyn_cast<DictionaryAttr>(a)) { NamedAttrList vs; for (auto v : d) vs.set(v.getName(), retarget(v.getValue())); return vs.getDictionary(ctx); }
    return a;
  };
  circuit->setAttr("rawAnnotations", retarget(raw)); circuit.setName(wrapperName);
  return success();
}
