// See LICENSE for license details.
// Oracle: TimingModel.scala:151-167 and FASEDMemoryTimingModel MCR words 14-17.
// Materialization requires a free bank symbol and preserves top/annotations.
// Attachment requires positive retained maxFlight and the 35/64/4-bit FASED profile,
// uninstantiated response-error top, unique sim chain to response releaser,
// exact model reset/fire and timing request interfaces.
// Annotations consumed: none.
// Annotations produced: none; retained top port targets explicitly retargeted.
// IR mutations: expose accepted target R beats through the response hierarchy,
// add four UInt<32> counters and decoded read-only MCR lanes at bytes 56-68.
// Analyses required: mapped FASED request admission and response release.
// Analyses preserved: existing channels, constructors and port identities.
// Output invariants: count AW/AR transactions and all W/R beats, wrapping at
// 32 bits; state/reset advance only on targetFire. Read-only assertions use
// host reset independently. Counter state is independent of request capacity.
// Existing response and request drivers unchanged.
#include "goldengate/FASEDGeometry.h"
#include "goldengate/FASEDStatistics.h"
#include "mlir/IR/Builders.h"
#include "goldengate/FASEDBankStage.h"
#include <functional>
#include <tuple>
using namespace mlir;
using namespace circt::firrtl;

namespace {
constexpr llvm::StringLiteral bankName = "GGFASEDStatistics";
constexpr llvm::StringLiteral controlName = "fased_statistics_mcr";
SmallVector<PortInfo> statisticsPorts(MLIRContext *ctx) {
  OpBuilder b(ctx);
  auto uint = [&](unsigned width) { return UIntType::get(ctx, width, false); };
  auto bit = uint(1);
  auto token = BundleType::get(ctx, {{b.getStringAttr("ready"), true, bit},
      {b.getStringAttr("valid"), false, bit}, {b.getStringAttr("bits"), false, uint(32)}});
  auto words = FVectorType::get(token, 4);
  auto mcr = BundleType::get(ctx, {{b.getStringAttr("read"), false, words},
      {b.getStringAttr("write"), true, words}, {b.getStringAttr("wstrb"), true, uint(4)}});
  SmallVector<PortInfo> ports{{b.getStringAttr("clock"), ClockType::get(ctx), Direction::In}};
  for (auto name : {"hostReset", "modelReset", "targetFire", "awFire", "arFire", "wFire", "rFire"})
    ports.push_back({b.getStringAttr(name), bit, Direction::In});
  ports.push_back({b.getStringAttr("mcr"), mcr, Direction::Out});
  return ports;
}
struct StatisticsAttachment {
  FModuleOp inner;
  unsigned indices[5];
  SmallVector<FModuleOp> modules;
  SmallVector<InstanceOp> chain;
  InstanceOp releaser;
  unsigned rIndex;
};
LogicalResult attachmentBoundary(CircuitOp circuit,const goldengate::FASEDModelStage &stage, StatisticsAttachment &boundary,
    std::string &error) {
  auto modelName=[&](llvm::StringRef name){return stage.name(name);};
  auto geometry = stage.geometry(circuit);
  if (!goldengate::validFASEDGeometry(geometry)) {
    error = "invalid FASED target geometry"; return failure();
  }
  auto reject = [&](llvm::StringRef s) { error = s.str(); return failure(); };
  if(!stage.accepts(circuit))
    return reject("FASED statistics require the active response-error wrapper");
  FModuleOp inner, engine;
  for (auto m : circuit.getOps<FModuleLike>()) {
    if (m.getName() == stage.wrapper)
      return reject("FASED statistics wrapper already exists");
    if (m.getName() == circuit.getName()) inner = dyn_cast<FModuleOp>(m.getOperation());
    if (m.getName() == modelName("GGFASEDTokenEngine")) engine = dyn_cast<FModuleOp>(m.getOperation());
  }
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!inner || !raw) return reject("FASED statistics need a top and retained annotations");
  auto key = engine ? engine->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor") : DictionaryAttr();
  auto edge = goldengate::getFASEDEffectiveEdge(circuit, key);
  auto flight = edge ? edge.getAs<IntegerAttr>("maxFlight") : IntegerAttr();
  if (!flight || isa<BoolAttr>(flight) || flight.getValue().getBitWidth() > 64 || flight.getInt() <= 0)
    return reject("FASED statistics require a positive retained maxFlight constructor");
  auto *ctx = circuit.getContext(); OpBuilder b(ctx);
  auto uint = [&](unsigned width) { return UIntType::get(ctx, width, false); };
  auto bit = uint(1);
  auto payload = [&](std::initializer_list<std::pair<llvm::StringRef, unsigned>> fields) {
    SmallVector<BundleType::BundleElement> elements;
    for (auto [name, width] : fields) elements.push_back({b.getStringAttr(name), false, uint(width)});
    return BundleType::get(ctx, elements);
  };
  auto channel = [&](BundleType bits, bool flip) {
    return BundleType::get(ctx, {{b.getStringAttr("ready"), flip, bit},
      {b.getStringAttr("valid"), false, bit}, {b.getStringAttr("bits"), false, bits}});
  };
  auto address = payload({{"user",1},{"id",geometry.idBits},{"region",4},{"qos",4},{"prot",3},{"cache",4},
      {"lock",1},{"burst",2},{"size",3},{"len",8},{"addr",geometry.addrBits}});
  auto data = payload({{"user",1},{"strb",geometry.dataBits/8},{"id",geometry.idBits},{"last",1},{"data",geometry.dataBits}});
  auto requests = BundleType::get(ctx, {{b.getStringAttr("aw"),false,channel(address,false)},
      {b.getStringAttr("w"),false,channel(data,false)}, {b.getStringAttr("ar"),false,channel(address,false)}});
  auto response = channel(payload({{"user",1},{"id",geometry.idBits},{"last",1},{"data",geometry.dataBits},{"resp",2}}), true);
  const std::string required[]{"hostClock","hostReset",modelName("fased_model_reset"),modelName("fased_tfire"),modelName("fased_timing_requests")};
  const Type types[]{ClockType::get(ctx),bit,bit,bit,requests};
  const Direction directions[]{Direction::In,Direction::In,Direction::Out,Direction::Out,Direction::Out};
  unsigned indices[5];
  for (unsigned j=0; j<5; ++j) {
    std::optional<unsigned> index;
    for (auto [i,p] : llvm::enumerate(inner.getPorts()))
      if (p.name==required[j] && p.type==types[j] && p.direction==directions[j]) index=i;
    if (!index) return reject("FASED statistics need exact clock/reset/fire and timing request ports");
    indices[j]=*index;
  }
  const std::string observationName = modelName("fased_accepted_r_fire");
  SmallVector<FModuleOp> modules;SmallVector<InstanceOp> chain;
  if(failed(goldengate::getFASEDResponsePath(circuit,stage.modelWrapper("FASEDResponseReleaserWrapper"),observationName,modules,chain,error)))return failure();
  for(auto m:modules)for(auto p:m.getPorts())if(p.name==modelName(controlName))return reject("FASED statistics MCR boundary already exists");
  InstanceOp releaser; std::optional<unsigned> rIndex;
  for (auto i : modules.back().getOps<InstanceOp>())
    if (i.getName()=="releaser" && i.getModuleName()==modelName("GGFASEDResponseReleaser")) releaser=i;
  if (releaser) for (unsigned i=0; i<releaser.getNumResults(); ++i)
    if (releaser.getPortNameStr(i)=="r" && releaser.getResult(i).getType()==response &&
        releaser.getPortDirection(i)==Direction::Out) rIndex=i;
  if (!rIndex) return reject("FASED statistics need the exact releaser target R response");

  boundary.inner = inner;
  std::copy(std::begin(indices), std::end(indices), std::begin(boundary.indices));
  boundary.modules = std::move(modules); boundary.chain = std::move(chain);
  boundary.releaser = releaser; boundary.rIndex = *rIndex;
  return success();
}
} // namespace

LogicalResult goldengate::materializeFASEDStatistics(CircuitOp circuit,
    FModuleOp &result, std::string &error) {
  for (auto module : circuit.getOps<FModuleLike>())
    if (module.getName() == bankName) {
      error = "FASED statistics module already exists";
      return failure();
    }
  auto *ctx = circuit.getContext(); OpBuilder b(ctx); auto loc = circuit.getLoc();
  auto uint = [&](unsigned width) { return UIntType::get(ctx, width, false); };
  auto bit = uint(1);
  auto connect = [&](Value dest, Value src) { b.create<StrictConnectOp>(loc, dest, src); };
  auto field = [&](Value v, llvm::StringRef n) -> Value { return b.create<SubfieldOp>(loc, v, n); };
  auto both = [&](Value a, Value z) -> Value { return b.create<AndPrimOp>(loc, a, z); };
  // Local lanes 0-3 retain global words 14-17 (56-68 bytes).
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto bank=b.create<FModuleOp>(loc,b.getStringAttr(bankName),
      ConventionAttr::get(ctx,Convention::Internal),statisticsPorts(ctx));
  const llvm::StringRef names[]{"totalWriteBeats","totalReadBeats","totalWrites","totalReads"};
  SmallVector<Attribute> registers;
  for (unsigned i=0;i<4;++i) registers.push_back(b.getDictionaryAttr({
      b.getNamedAttr("name",b.getStringAttr(names[i])),
      b.getNamedAttr("offset",b.getI32IntegerAttr(56+4*i)),
      b.getNamedAttr("readable",b.getBoolAttr(true)),
      b.getNamedAttr("writeable",b.getBoolAttr(false))}));
  bank->setAttr("goldengate.mmioRegisters",b.getArrayAttr(registers));
  b.setInsertionPointToStart(bank.getBodyBlock());
  auto arg = [&](unsigned i) { return bank.getBodyBlock()->getArgument(i); };
  auto slot = [&](llvm::StringRef group, unsigned i) -> Value {
    return b.create<SubindexOp>(loc, field(arg(8), group), i);
  };
  Value one = b.create<ConstantOp>(loc, bit, APInt(1, 1));
  Value zero=b.create<ConstantOp>(loc,uint(32),APInt(32,0));
  Value increment=b.create<ConstantOp>(loc,uint(32),APInt(32,1));
  Value enabled=b.create<NotPrimOp>(loc,arg(1));
  Value modelReset=both(arg(2),arg(3));
  const unsigned events[]{6,7,4,5};
  for (unsigned i=0;i<4;++i) {
    Value reg=b.create<RegResetOp>(loc,uint(32),arg(0),modelReset,zero,names[i]).getResult();
    Value next=b.create<BitsPrimOp>(loc,b.create<AddPrimOp>(loc,reg,increment),31,0);
    connect(reg,b.create<MuxPrimOp>(loc,both(arg(3),arg(events[i])),next,reg));
    Value write=slot("write",i),read=slot("read",i);
    connect(field(read,"bits"),reg);
    connect(field(read,"valid"),one);connect(field(write,"ready"),one);
    // The recorded SFC MCRIO.bindReg host RTL diagnoses read-only writes
    // without terminating simulation. Keep diagnostics on the host clock,
    // independently of the target-fire/model-reset counter update policy.
    b.create<PrintFOp>(loc,arg(0),both(enabled,field(write,"valid")),
        "Assertion failed: Register "+names[i].str()+" is read only\n",ValueRange{},"");
  }

  result = bank;
  return success();
}

static LogicalResult attachFASEDStatisticsOne(CircuitOp circuit,
    FModuleOp bank,const goldengate::FASEDModelStage &stage,std::string &error) {
  auto modelName=[&](llvm::StringRef name){return stage.name(name);};
  StatisticsAttachment boundary;
  if (failed(attachmentBoundary(circuit,stage,boundary,error))) return failure();
  auto reject = [&](llvm::StringRef why) { error = why.str(); return failure(); };
  if (!bank || (bank->getParentOp()!=circuit.getOperation() && !stage.validateOnly) || bank.getName() != modelName(bankName))
    return reject("FASED statistics attachment requires its materialized bank in this circuit");
  auto *ctx = circuit.getContext(); OpBuilder b(ctx); auto loc = circuit.getLoc();
  auto expected = statisticsPorts(ctx); auto actual = bank.getPorts();
  if (actual.size() != expected.size()) return reject("FASED statistics bank needs exactly nine ports");
  for (auto [i, port] : llvm::enumerate(actual))
    if (port.name != expected[i].name || port.type != expected[i].type ||
        port.direction != expected[i].direction)
      return reject("FASED statistics bank ports differ from the clock/reset/event/four-word MCR boundary");
  bool used = false;
  circuit.walk([&](InstanceOp i) { used |= i.getModuleName() == bank.getName(); });
  if (used) return reject("FASED statistics attachment requires an uninstantiated bank");
  auto inner = boundary.inner; auto &indices = boundary.indices;
  auto &modules = boundary.modules; auto &chain = boundary.chain;
  auto releaser = boundary.releaser; auto rIndex = boundary.rIndex;
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  auto bit = UIntType::get(ctx, 1, false); auto mcr = expected[8].type;
  const std::string observationName = modelName("fased_accepted_r_fire");
  if(stage.validateOnly)return success();
  // All validation precedes mutations. The appended observation is consumed
  // internally by this wrapper, so the original top interface is preserved.
  auto originalPorts=inner.getPorts();
  for (unsigned j=modules.size(); j-- > 0;) {
    SmallVector<std::pair<unsigned,PortInfo>> added{{modules[j].getNumPorts(),
        PortInfo(b.getStringAttr(observationName),bit,Direction::Out)}};
    modules[j].insertPorts(added);
    if (j) {
      auto replacement=chain[j-1].cloneAndInsertPorts(added);
      for (auto attr : chain[j-1]->getAttrs())
        if (!replacement->hasAttr(attr.getName())) replacement->setAttr(attr.getName(),attr.getValue());
      for (unsigned i=0; i<chain[j-1].getNumResults(); ++i)
        chain[j-1].getResult(i).replaceAllUsesWith(replacement.getResult(i));
      chain[j-1].erase(); chain[j-1]=replacement;
    }
  }
  auto connect = [&](Value dest, Value src) { b.create<StrictConnectOp>(loc,dest,src); };
  auto field = [&](Value v, llvm::StringRef n)->Value { return b.create<SubfieldOp>(loc,v,n); };
  auto both = [&](Value a, Value z)->Value { return b.create<AndPrimOp>(loc,a,z); };
  for (unsigned j=0; j+1<modules.size(); ++j) {
    b.setInsertionPointToEnd(modules[j].getBodyBlock());
    connect(modules[j].getArguments().back(),chain[j].getResults().back());
  }
  b.setInsertionPointToEnd(modules.back().getBodyBlock());
  Value r=releaser.getResult(rIndex);
  connect(modules.back().getArguments().back(),both(field(r,"ready"),field(r,"valid")));


  SmallVector<PortInfo> ports; SmallVector<unsigned> copied;
  for (auto [i, port] : llvm::enumerate(originalPorts)) {
    copied.push_back(i); ports.push_back(port);
  }
  ports.push_back({b.getStringAttr(modelName(controlName)), mcr, Direction::Out});
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper = b.create<FModuleOp>(loc, b.getStringAttr(llvm::StringRef(stage.wrapper)), inner.getConventionAttr(), ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim = b.create<InstanceOp>(loc, inner, "sim"), mmio = b.create<InstanceOp>(loc, bank, "statistics");
  auto outer = [&](unsigned i) { return wrapper.getBodyBlock()->getArgument(llvm::find(copied, i) - copied.begin()); };
  for (auto [j, i] : llvm::enumerate(copied)) {
    auto port = inner.getPortDirection(i); Value external = wrapper.getBodyBlock()->getArgument(j);
    b.create<ConnectOp>(loc, port == Direction::In ? sim.getResult(i) : external,
                             port == Direction::In ? external : sim.getResult(i));
  }
  connect(mmio.getResult(0),outer(indices[0]));connect(mmio.getResult(1),outer(indices[1]));
  connect(mmio.getResult(2),sim.getResult(indices[2]));connect(mmio.getResult(3),sim.getResult(indices[3]));
  Value timing=sim.getResult(indices[4]);
  for (auto [name,index] : {std::pair<llvm::StringRef,unsigned>{"aw",4},{"ar",5},{"w",6}}) {
    Value channel=field(timing,name);
    connect(mmio.getResult(index),both(field(channel,"ready"),field(channel,"valid")));
  }
  connect(mmio.getResult(7),sim.getResults().back());
  b.create<ConnectOp>(loc,wrapper.getArguments().back(),mmio.getResult(8));

  std::string oldPrefix = "~" + circuit.getName().str(), newPrefix = "~" + llvm::StringRef(stage.wrapper).str();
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
          suffix.replace(0, modulePrefix.size(), "|" + llvm::StringRef(stage.wrapper).str() + ">"); break;
        }
      }
      return b.getStringAttr(newPrefix + suffix);
    }
    if (auto arr = dyn_cast<ArrayAttr>(a)) { SmallVector<Attribute> vs; for (auto v : arr) vs.push_back(retarget(v)); return b.getArrayAttr(vs); }
    if (auto d = dyn_cast<DictionaryAttr>(a)) { NamedAttrList vs; for (auto v : d) vs.set(v.getName(), retarget(v.getValue())); return vs.getDictionary(ctx); }
    return a;
  };
  circuit->setAttr("rawAnnotations", retarget(raw)); circuit.setName(llvm::StringRef(stage.wrapper));
  return success();
}

LogicalResult goldengate::attachFASEDStatistics(CircuitOp circuit,FModuleOp bank,std::string &error) {
  return runFASEDBankStage(circuit,bank,bankName,"FASEDResponseErrorsWrapper","FASEDStatisticsWrapper",attachFASEDStatisticsOne,error);
}
LogicalResult goldengate::addFASEDStatistics(CircuitOp circuit,std::string &error) {
  return runFASEDBankStage(circuit,FModuleOp(),bankName,"FASEDResponseErrorsWrapper","FASEDStatisticsWrapper",attachFASEDStatisticsOne,error,materializeFASEDStatistics);
}
