// See LICENSE for license details.
// Oracle: TimingModel.scala 234-254, LatencyPipe.awQueue (SFC Queue_14).
// Required input invariants: uninstantiated legacy or selected Print write latency top, constructor-matched
// AXI LatencyPipe profile, exact model clock/reset/fire, request and
// completion bundles. Only ID is used from AW metadata in this no-LLC model.
// Annotations consumed/produced: none. Retained targets on copied ports move to
// the new top; consumed completion targets stay on the instantiated inner top.
// IR mutations: add a min(16,maxFlight)-entry flow-through ID RAM queue; bind enqueue to
// AW.fire and its head to write completion ID; replace external completion
// metadata with an external pairing pulse. No request admission is changed.
// Analyses required/preserved: retained bridge constructor; no cached analyses.
// Output invariants: verified FIRRTL; queue state/reset/RAM/assertions advance
// only on targetFire. Capacity is diagnostic, never an AW acceptance gate.
// Pending AW/W counters will supply the pairing pulse in a subsequent pass.
#include "goldengate/FASEDGeometry.h"
#include "goldengate/FASEDTimingAWQueue.h"
#include "goldengate/FASEDRequestLimits.h"
#include "mlir/IR/Builders.h"
#include "goldengate/FASEDModelStage.h"
#include "llvm/Support/MathExtras.h"
#include <algorithm>
#include <functional>
using namespace mlir;
using namespace circt::firrtl;

static LogicalResult addFASEDTimingAWQueueOne(CircuitOp circuit,unsigned modelIndex,unsigned modelCount,
    bool selectedModel,bool validateOnly,std::string &error) {
  using namespace goldengate;
  FASEDModelStage stage(modelIndex,modelCount,selectedModel,validateOnly,"FASEDWriteLatencyWrapper","FASEDTimingAWQueueWrapper");
  llvm::StringRef wrapperName=stage.wrapper;
  auto modelName=[&](llvm::StringRef base){return stage.name(base);};
  auto geometry = stage.geometry(circuit);
  if (!goldengate::validFASEDGeometry(geometry)) {
    error = "invalid FASED target geometry"; return failure();
  }
  // Retain the historical helper symbol; its storage follows the constructor.
  const std::string helperName = modelName("GGFASEDTimingAWQueue10");
  auto reject = [&](llvm::StringRef why) { error = why.str(); return failure(); };
  if (!stage.accepts(circuit))
    return reject("FASED timing AW queue requires the active write latency wrapper");
  FModuleOp inner, engine;
  for (auto m : circuit.getOps<FModuleLike>()) {
    if (m.getModuleName() == helperName || m.getModuleName() == wrapperName)
      return reject("FASED timing AW queue helper or wrapper already exists");
    if (m.getModuleName() == circuit.getName()) inner = dyn_cast<FModuleOp>(m.getOperation());
    if (m.getModuleName() == modelName("GGFASEDTokenEngine")) engine = dyn_cast<FModuleOp>(m.getOperation());
  }
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!inner || !engine || !raw) return reject("FASED timing AW queue needs top, engine and annotations");
  auto key = engine->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor");
  auto widths = key ? key.getAs<DictionaryAttr>("axi4Widths") : DictionaryAttr();
  auto has = [&](llvm::StringRef n, int w) {
    auto a = widths ? widths.getAs<IntegerAttr>(n) : IntegerAttr(); return a && !isa<BoolAttr>(a) && a.getValue().getBitWidth()<=64 && a.getInt() == w;
  };
  if (!has("addrBits", geometry.addrBits) || !has("dataBits", geometry.dataBits) || !has("idBits", geometry.idBits))
    return reject("FASED timing AW queue requires constructor-matched AXI widths");
  unsigned depth, countWidth;
  if (failed(getFASEDRequestLimitProfile(circuit, key, depth, countWidth, error))) return failure();
  const unsigned pointerWidth = std::max(1u, llvm::Log2_64_Ceil(depth));
  auto *ctx = circuit.getContext(); OpBuilder b(ctx); auto loc = circuit.getLoc();
  auto uint = [&](unsigned w) { return UIntType::get(ctx, w, false); }; auto bit = uint(1);
  auto payload = [&](std::initializer_list<std::pair<llvm::StringRef, unsigned>> fields) {
    SmallVector<BundleType::BundleElement> es;
    for (auto [n, w] : fields) es.push_back({b.getStringAttr(n), false, uint(w)});
    return BundleType::get(ctx, es);
  };
  auto decoupled = [&](BundleType bits) {
    return BundleType::get(ctx, {{b.getStringAttr("ready"), true, bit},
      {b.getStringAttr("valid"), false, bit}, {b.getStringAttr("bits"), false, bits}});
  };
  auto metadata = decoupled(payload({{"id",geometry.idBits}}));
  auto completion = BundleType::get(ctx, {{b.getStringAttr("valid"),false,bit},
      {b.getStringAttr("bits"),false,payload({{"id",geometry.idBits}})}});
  auto address = payload({{"user",1},{"id",geometry.idBits},{"region",4},{"qos",4},{"prot",3},{"cache",4},
      {"lock",1},{"burst",2},{"size",3},{"len",8},{"addr",geometry.addrBits}});
  auto data = payload({{"user",1},{"strb",geometry.dataBits/8},{"id",geometry.idBits},{"last",1},{"data",geometry.dataBits}});
  auto requests = BundleType::get(ctx, {{b.getStringAttr("aw"),false,decoupled(address)},
      {b.getStringAttr("w"),false,decoupled(data)},{b.getStringAttr("ar"),false,decoupled(address)}});
  const std::string names[]{"hostClock", modelName("fased_model_reset"), modelName("fased_tfire"),
      modelName("fased_timing_requests"), modelName("fased_write_completion")};
  const Type types[]{ClockType::get(ctx), bit, bit, requests, completion};
  const Direction dirs[]{Direction::In, Direction::Out, Direction::Out, Direction::Out, Direction::In};
  unsigned indices[5];
  for (unsigned j = 0; j < 5; ++j) {
    std::optional<unsigned> i;
    for (auto [n, p] : llvm::enumerate(inner.getPorts()))
      if (p.name == names[j] && p.type == types[j] && p.direction == dirs[j]) i = n;
    if (!i) return reject("FASED timing AW queue needs exact model clock/reset/fire/request/completion boundaries");
    indices[j] = *i;
  }
  for (auto p : inner.getPorts())
    if (p.name == modelName("fased_write_pair_complete") || p.name == modelName("fased_timing_aw_queue_ready"))
      return reject("FASED timing AW queue boundary already exists");
  bool used = false; circuit.walk([&](InstanceOp i) { used |= i.getModuleName() == inner.getName(); });
  if (used) return reject("FASED timing AW queue needs an uninstantiated top");
  SmallVector<PortInfo> hp{{b.getStringAttr("clock"), types[0], Direction::In},
      {b.getStringAttr("reset"), bit, Direction::In}, {b.getStringAttr("targetFire"), bit, Direction::In},
      {b.getStringAttr("enq"), metadata, Direction::In}, {b.getStringAttr("deq"), metadata, Direction::Out}};
  if(validateOnly)return success();
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto helper = b.create<FModuleOp>(loc, b.getStringAttr(helperName), ConventionAttr::get(ctx, Convention::Internal), hp);
  b.setInsertionPointToStart(helper.getBodyBlock());
  auto arg = [&](unsigned i) { return helper.getBodyBlock()->getArgument(i); };
  auto field = [&](Value v, llvm::StringRef n)->Value { return b.create<SubfieldOp>(loc, v, n); };
  auto connect = [&](Value d, Value s) { b.create<StrictConnectOp>(loc, d, s); };
  auto both = [&](Value a, Value z)->Value { return b.create<AndPrimOp>(loc, a, z); };
  auto neg = [&](Value a)->Value { return b.create<NotPrimOp>(loc, a); };
  auto mux = [&](Value c, Value a, Value z)->Value { return b.create<MuxPrimOp>(loc, c, a, z); };
  auto constant = [&](unsigned w, uint64_t n)->Value { return b.create<ConstantOp>(loc, uint(w), APInt(w,n)); };
  Value enabledReset = both(arg(1),arg(2));
  auto reg = [&](unsigned w, llvm::StringRef n)->Value {
    return b.create<RegResetOp>(loc,uint(w),arg(0),enabledReset,constant(w,0),n).getResult();
  };
  Value ep = reg(pointerWidth,"enq_ptr_value"), dp = reg(pointerWidth,"deq_ptr_value"), mf = reg(1,"maybe_full");
  Value equal = b.create<EQPrimOp>(loc,ep,dp), empty = both(equal,neg(mf)), full = both(equal,mf);
  Value ready = neg(full), ev = field(arg(3),"valid"), dr = field(arg(4),"ready"), eb = field(arg(3),"bits");
  SmallVector<Type> memoryTypes{MemOp::getTypeForPort(depth,uint(geometry.idBits),MemOp::PortKind::Read),
      MemOp::getTypeForPort(depth,uint(geometry.idBits),MemOp::PortKind::Write)};
  SmallVector<Attribute> memoryNames{b.getStringAttr("read"),b.getStringAttr("write")};
  auto ram = b.create<MemOp>(loc,memoryTypes,0,1,depth,RUWAttr::Undefined,memoryNames,"ram");
  Value reader=ram.getResult(0),writer=ram.getResult(1);
  connect(field(reader,"clk"),arg(0));connect(field(reader,"en"),constant(1,1));connect(field(reader,"addr"),dp);
  Value packed=field(reader,"data");
  Value id=mux(empty,field(eb,"id"),packed);
  Value valid=b.create<OrPrimOp>(loc,ev,neg(empty));
  connect(field(arg(3),"ready"),ready);connect(field(arg(4),"valid"),valid);
  connect(field(field(arg(4),"bits"),"id"),id);
  Value push=both(both(ready,ev),neg(both(empty,dr)));
  Value pop=both(neg(empty),both(valid,dr));
  auto increment = [&](Value pointer)->Value {
    return mux(b.create<EQPrimOp>(loc,pointer,constant(pointerWidth,depth-1)),constant(pointerWidth,0),
      b.create<BitsPrimOp>(loc,b.create<AddPrimOp>(loc,pointer,constant(pointerWidth,1)),pointerWidth-1,0));
  };
  connect(ep,mux(both(arg(2),push),increment(ep),ep));connect(dp,mux(both(arg(2),pop),increment(dp),dp));
  connect(mf,mux(both(arg(2),b.create<XorPrimOp>(loc,push,pop)),push,mf));
  connect(field(writer,"clk"),arg(0));connect(field(writer,"en"),both(arg(2),push));
  connect(field(writer,"addr"),ep);connect(field(writer,"mask"),constant(1,1));
  connect(field(writer,"data"),field(eb,"id"));
  Value permitted=b.create<OrPrimOp>(loc,ready,neg(ev));
  b.create<AssertOp>(loc,arg(0),permitted,both(arg(2),neg(arg(1))),
      "AW queue in SplitTransaction timing model would overflow.",ValueRange{},"");

  SmallVector<PortInfo> ports; SmallVector<unsigned> copied;
  for (auto [i,p] : llvm::enumerate(inner.getPorts()))
    if (i != indices[4]) { copied.push_back(i); ports.push_back(p); }
  unsigned added = ports.size();
  ports.push_back({b.getStringAttr(modelName("fased_write_pair_complete")),bit,Direction::In});
  ports.push_back({b.getStringAttr(modelName("fased_timing_aw_queue_ready")),bit,Direction::Out});
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper=b.create<FModuleOp>(loc,b.getStringAttr(wrapperName),inner.getConventionAttr(),ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim=b.create<InstanceOp>(loc,inner,"sim"),queue=b.create<InstanceOp>(loc,helper,"timingAW");
  for (auto [j,i] : llvm::enumerate(copied)) {
    Value v=wrapper.getBodyBlock()->getArgument(j);auto p = inner.getPortDirection(i);
    b.create<ConnectOp>(loc,p==Direction::In?sim.getResult(i):v,p==Direction::In?v:sim.getResult(i));
  }
  connect(queue.getResult(0),wrapper.getBodyBlock()->getArgument(llvm::find(copied,indices[0])-copied.begin()));
  for(unsigned j=1;j<3;++j)connect(queue.getResult(j),sim.getResult(indices[j]));
  Value aw=field(sim.getResult(indices[3]),"aw"), enq=queue.getResult(3), deq=queue.getResult(4);
  Value accepted=both(field(aw,"ready"),field(aw,"valid"));
  connect(field(enq,"valid"),accepted);
  connect(field(field(enq,"bits"),"id"),field(field(aw,"bits"),"id"));
  Value paired=wrapper.getBodyBlock()->getArgument(added);
  connect(field(deq,"ready"),paired);
  Value completed=sim.getResult(indices[4]);
  connect(field(completed,"valid"),paired);
  connect(field(field(completed,"bits"),"id"),field(field(deq,"bits"),"id"));
  connect(wrapper.getBodyBlock()->getArgument(added+1),field(enq,"ready"));
  std::string oldPrefix="~"+circuit.getName().str(),newPrefix="~"+wrapperName.str(),modulePrefix="|"+inner.getName().str()+">";
  std::function<Attribute(Attribute)> retarget=[&](Attribute attr)->Attribute {
    if(auto s=dyn_cast<StringAttr>(attr)) {
      auto v=s.getValue();if(v==oldPrefix)return b.getStringAttr(newPrefix);
      if(!v.consume_front(oldPrefix+"|"))return attr;
      std::string suffix="|"+v.str();llvm::StringRef ref(suffix);
      if(ref.consume_front(modulePrefix)) {
        auto n=ref.take_front(ref.find_first_of(".["));
        for(auto i:copied)if(n==inner.getPortName(i)){suffix="|"+wrapperName.str()+">"+ref.str();break;}
      }
      return b.getStringAttr(newPrefix+suffix);
    }
    if(auto a=dyn_cast<ArrayAttr>(attr)){SmallVector<Attribute> values;for(auto v:a)values.push_back(retarget(v));return b.getArrayAttr(values);}
    if(auto d=dyn_cast<DictionaryAttr>(attr)){NamedAttrList values;for(auto v:d)values.set(v.getName(),retarget(v.getValue()));return values.getDictionary(ctx);}
    return attr;
  };
  SmallVector<Attribute> annotations;for(auto a:raw)annotations.push_back(retarget(a));
  circuit->setAttr("rawAnnotations",b.getArrayAttr(annotations));circuit.setName(wrapperName);return success();
}

LogicalResult goldengate::addFASEDTimingAWQueue(CircuitOp circuit,std::string &error) {
  return runFASEDModelStage(circuit,error,addFASEDTimingAWQueueOne);
}
