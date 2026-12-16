// See LICENSE for license details.
// Oracle: EgressUnit.scala ReadEgress, with direct or translated queue IDs.
// Requests address the synchronous buffer immediately on targetFire. The
// current ID is not reset; only its valid bit is. A new request wins over an
// accepted final beat. Neither retirement nor dequeue-ready includes the
// buffer's valid bit: token readiness guarantees that on legal target cycles.
// Timing-model requests/response payload remain explicit until model lowering.
// Required input: uninstantiated legacy or selected Print read-buffer top,
// exact clock/reset/fire/readiness/dequeue ports, 35/64/4 no-ROB key with one or two requests per ID.
// Annotations: consume none; transfer copied ports and mapped response leaves
// recursively in rawAnnotations; retain targets of consumed internal ports.
// IR mutations: append shared scheduler and wrapper, replace circuit root/archive.
// Analyses: require constructor/port identity; preserve all existing module,
// port, SSA and attached annotation identities. Output is verified FIRRTL with
// explicit timing-model request/response ports and qualified reset/token fire.
#include "goldengate/FASEDReadScheduler.h"
#include "mlir/IR/Builders.h"
#include "goldengate/FASEDModelStage.h"
#include "goldengate/FASEDGeometry.h"
#include "goldengate/FASEDReadTranslation.h"
#include <functional>
using namespace mlir;
using namespace circt::firrtl;

static LogicalResult addFASEDReadSchedulerOne(CircuitOp circuit,unsigned modelIndex,unsigned modelCount,
    bool selected,bool validateOnly,std::string &error) {
  using namespace goldengate;
  FASEDModelStage stage(modelIndex,modelCount,selected,validateOnly,"FASEDReadBufferWrapper","FASEDReadSchedulerWrapper");
  llvm::StringRef wrapperName=stage.wrapper;
  auto modelName=[&](llvm::StringRef base){return stage.name(base);};
  auto geometry = stage.geometry(circuit);
  const std::string helperName=modelName("GGFASEDReadScheduler");
  auto reject = [&](llvm::StringRef s) { error=s.str();return failure(); };
  if (!stage.accepts(circuit))
    return reject("FASED read scheduler requires the active read buffer wrapper");
  FModuleOp inner,engine;
  for (auto m:circuit.getOps<FModuleLike>()) {
    if (m.getModuleName()==helperName || m.getModuleName()==wrapperName)
      return reject("FASED read scheduler helper or wrapper already exists");
    if (m.getModuleName()==circuit.getName()) inner=dyn_cast<FModuleOp>(m.getOperation());
    if (m.getModuleName()==modelName("GGFASEDTokenEngine")) engine=dyn_cast<FModuleOp>(m.getOperation());
  }
  auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!inner || !engine || !raw) return reject("FASED read scheduler needs top, engine and annotations");
  auto key=engine->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor");
  auto edge=goldengate::getFASEDEffectiveEdge(circuit, key);
  auto widths=key?key.getAs<DictionaryAttr>("axi4Widths"):DictionaryAttr();
  auto has=[&](DictionaryAttr d,llvm::StringRef n,int v) { auto a=d?d.getAs<IntegerAttr>(n):IntegerAttr();return a&&!isa<BoolAttr>(a)&&a.getValue().getBitWidth()<=64&&a.getInt()==v; };
  auto reuse=edge?edge.getAs<IntegerAttr>("idReuse"):IntegerAttr();
  auto flight=edge?edge.getAs<IntegerAttr>("maxFlight"):IntegerAttr();
  if (!reuse || !flight || !edge.getAs<IntegerAttr>("maxReadTransfer") ||
      !validFASEDGeometry(geometry) || !has(widths, "addrBits", geometry.addrBits) ||
      !has(widths, "idBits", geometry.idBits))
    return reject("FASED requires a valid byte-addressable AXI data width, "
                  "transfer lengths, ID reuse and maxFlight");

  unsigned capacity=getFASEDEffectiveCapacity(circuit,geometry);
  if(!capacity)return reject("FASED read scheduler needs positive request capacity");
  bool translated=needsFASEDReadTranslation(geometry,capacity);
  unsigned addressWidth=translated?llvm::Log2_64_Ceil(capacity):geometry.idBits;
  auto *ctx=circuit.getContext();OpBuilder b(ctx);auto loc=circuit.getLoc();
  auto uint=[&](unsigned w) {return UIntType::get(ctx,w,false);};auto bit=uint(1);
  auto bundle=[&](std::initializer_list<std::pair<llvm::StringRef,unsigned>> es) {
    SmallVector<BundleType::BundleElement> fields;for(auto [n,w]:es) fields.push_back({b.getStringAttr(n),false,uint(w)});return BundleType::get(ctx,fields);
  };
  auto stored = bundle({{"data", geometry.dataBits}, {"last", 1}});
  auto token=BundleType::get(ctx,{{b.getStringAttr("ready"),true,bit},{b.getStringAttr("valid"),false,bit},{b.getStringAttr("bits"),false,stored}});
  auto readiness=bundle({{"readValid",1},{"writeValid",1}});
  const std::string names[]{"hostClock",modelName("fased_egress_reset"),modelName("fased_tfire"),modelName("fased_egress_readiness"),modelName("fased_read_buffer_address"),modelName("fased_read_buffer_deq")};
  const Type types[]{ClockType::get(ctx),bit,bit,readiness,uint(addressWidth),token};
  const Direction dirs[]{Direction::In,Direction::Out,Direction::Out,Direction::In,Direction::In,Direction::Out};
  unsigned indices[6];
  for(unsigned j=0;j<6;++j) {
    std::optional<unsigned> i;
    for(auto [n,p]:llvm::enumerate(inner.getPorts())) if(p.name==names[j]&&p.type==types[j]&&p.direction==dirs[j]) i=n;
    if(!i) return reject("FASED read scheduler needs exact clock/reset/fire/readiness/buffer boundaries");indices[j]=*i;
  }
  for(auto p:inner.getPorts()) if(p.name==modelName("fased_write_egress_valid")||p.name==modelName("fased_read_egress_req")||p.name==modelName("fased_read_egress_resp"))
    return reject("FASED read scheduler boundary already exists");
  std::optional<unsigned> translationIndex;
  if(translated) {
    for(auto [i,p]:llvm::enumerate(inner.getPorts()))
      if(p.name==modelName("fased_read_translation")&&p.direction==Direction::In&&
          p.type==getFASEDReadTranslationType(ctx,capacity,geometry.idBits))translationIndex=i;
    if(!translationIndex)return reject("FASED read scheduler needs its exact physical-ID translation boundary");
  }
  bool used=false;circuit.walk([&](InstanceOp i){used|=i.getModuleName()==inner.getName();});
  if(used) return reject("FASED read scheduler needs an uninstantiated top");
  auto req=BundleType::get(ctx,{{b.getStringAttr("valid"),false,bit},{b.getStringAttr("bits"),false,uint(geometry.idBits)}});
  auto read = bundle({{"user", 1},
                      {"id", geometry.idBits},
                      {"last", 1},
                      {"data", geometry.dataBits},
                      {"resp", 2}});
  auto resp=BundleType::get(ctx,{{b.getStringAttr("tReady"),true,bit},{b.getStringAttr("hValid"),false,bit},{b.getStringAttr("tBits"),false,read}});
  if(validateOnly)return success();
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  SmallVector<PortInfo> hp{{b.getStringAttr("clock"),types[0],Direction::In},
      {b.getStringAttr("reset"),bit,Direction::In},{b.getStringAttr("targetFire"),bit,Direction::In},
      {b.getStringAttr("req"),req,Direction::In},{b.getStringAttr("bufferDeq"),token,Direction::In},
      {b.getStringAttr("bufferAddress"),uint(addressWidth),Direction::Out},{b.getStringAttr("resp"),resp,Direction::Out}};
  if(translated)hp.push_back({b.getStringAttr("translation"),getFASEDReadTranslationType(ctx,capacity,geometry.idBits),Direction::Out});
  auto helper=b.create<FModuleOp>(loc,b.getStringAttr(helperName),ConventionAttr::get(ctx,Convention::Internal),hp);
  b.setInsertionPointToStart(helper.getBodyBlock());
  auto arg=[&](unsigned i){return helper.getBodyBlock()->getArgument(i);};
  auto field=[&](Value v,llvm::StringRef n)->Value{return b.create<SubfieldOp>(loc,v,n);};
  auto connect=[&](Value d,Value s){b.create<StrictConnectOp>(loc,d,s);};
  auto constant=[&](unsigned w,uint64_t v)->Value{return b.create<ConstantOp>(loc,uint(w),APInt(w,v));};
  auto both=[&](Value a,Value z)->Value{return b.create<AndPrimOp>(loc,a,z);};
  auto mux=[&](Value c,Value a,Value z)->Value{return b.create<MuxPrimOp>(loc,c,a,z);};
  Value valid=b.create<RegResetOp>(loc,bit,arg(0),arg(1),constant(1,0),"currReqReg_valid").getResult();
  Value id=b.create<RegOp>(loc,uint(geometry.idBits),arg(0),"currReqReg_bits").getResult();
  Value start=both(arg(2),field(arg(3),"valid"));
  Value physicalValid,physicalId,lookupFire,lookup;
  Value ready;
  if(translated) {
    physicalValid=b.create<RegResetOp>(loc,bit,arg(0),arg(1),constant(1,0),"deqPIdReg_valid").getResult();
    physicalId=b.create<RegOp>(loc,uint(addressWidth),arg(0),"deqPIdReg_bits").getResult();
    lookup=arg(7);
    Value retry=both(valid,b.create<NotPrimOp>(loc,physicalValid));
    Value lookupValid=b.create<OrPrimOp>(loc,retry,start);
    connect(field(lookup,"vId"),mux(retry,id,field(arg(3),"bits")));
    connect(field(lookup,"valid"),lookupValid);
    lookupFire=both(lookupValid,field(lookup,"ready"));
    connect(arg(5),mux(lookupValid,field(lookup,"pId"),physicalId));
    ready=both(both(both(arg(2),valid),physicalValid),field(arg(6),"tReady"));
  } else ready=both(both(arg(2),valid),field(arg(6),"tReady"));
  Value data=field(arg(4),"bits"),done=both(ready,field(data,"last"));
  connect(valid,mux(start,constant(1,1),mux(done,constant(1,0),valid)));
  connect(id,mux(start,field(arg(3),"bits"),id));
  if(translated) {
    connect(physicalValid,mux(lookupFire,constant(1,1),mux(done,constant(1,0),physicalValid)));
    connect(physicalId,mux(lookupFire,field(lookup,"pId"),physicalId));
    connect(field(lookup,"freeValid"),done);connect(field(lookup,"freeId"),physicalId);
  } else connect(arg(5),mux(start,field(arg(3),"bits"),id));
  connect(field(arg(4),"ready"),ready);
  connect(field(arg(6),"hValid"),b.create<OrPrimOp>(loc,b.create<NotPrimOp>(loc,valid),both(translated?physicalValid:valid,field(arg(4),"valid"))));
  Value out=field(arg(6),"tBits");connect(field(out,"id"),id);
  for(auto n:{"data","last"}) connect(field(out,n),field(data,n));
  connect(field(out,"resp"),constant(2,0));connect(field(out,"user"),constant(1,0));

  SmallVector<PortInfo> ports;SmallVector<unsigned> copied;
  for(auto [i,p]:llvm::enumerate(inner.getPorts())) if(i!=indices[3]&&i!=indices[4]&&i!=indices[5]&&(!translationIndex||i!=*translationIndex)) {copied.push_back(i);ports.push_back(p);}
  unsigned added=ports.size();
  ports.push_back({b.getStringAttr(modelName("fased_write_egress_valid")),bit,Direction::In});
  ports.push_back({b.getStringAttr(modelName("fased_read_egress_req")),req,Direction::In});
  ports.push_back({b.getStringAttr(modelName("fased_read_egress_resp")),resp,Direction::Out});
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper=b.create<FModuleOp>(loc,b.getStringAttr(wrapperName),inner.getConventionAttr(),ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim=b.create<InstanceOp>(loc,inner,"sim"),scheduler=b.create<InstanceOp>(loc,helper,"readScheduler");
  for(auto [j,i]:llvm::enumerate(copied)) {
    auto p = inner.getPortDirection(i);Value v=wrapper.getBodyBlock()->getArgument(j);
    b.create<ConnectOp>(loc,p==Direction::In?sim.getResult(i):v,p==Direction::In?v:sim.getResult(i));
  }
  auto extra=[&](unsigned i){return wrapper.getBodyBlock()->getArgument(added+i);};
  connect(scheduler.getResult(0),wrapper.getBodyBlock()->getArgument(llvm::find(copied,indices[0])-copied.begin()));
  connect(scheduler.getResult(1),sim.getResult(indices[1]));connect(scheduler.getResult(2),sim.getResult(indices[2]));
  connect(scheduler.getResult(3),extra(1));b.create<ConnectOp>(loc,scheduler.getResult(4),sim.getResult(indices[5]));
  connect(sim.getResult(indices[4]),scheduler.getResult(5));b.create<ConnectOp>(loc,extra(2),scheduler.getResult(6));
  connect(field(sim.getResult(indices[3]),"readValid"),field(scheduler.getResult(6),"hValid"));
  connect(field(sim.getResult(indices[3]),"writeValid"),extra(0));
  if(translated)b.create<ConnectOp>(loc,sim.getResult(*translationIndex),scheduler.getResult(7));
  std::string oldPrefix="~"+circuit.getName().str(),newPrefix="~"+wrapperName.str(),modulePrefix="|"+inner.getName().str()+">";
  std::function<Attribute(Attribute)> retarget=[&](Attribute attr)->Attribute {
    if(auto s=dyn_cast<StringAttr>(attr)) {
      auto v=s.getValue();if(v==oldPrefix)return b.getStringAttr(newPrefix);if(!v.consume_front(oldPrefix+"|"))return attr;
      std::string suffix="|"+v.str();llvm::StringRef ref(suffix);
      if(ref.consume_front(modulePrefix)) {
        auto n=ref.take_front(ref.find_first_of(".["));for(auto i:copied)if(n==inner.getPortName(i)){suffix="|"+wrapperName.str()+">"+ref.str();break;}
        if(ref==modelName("fased_egress_readiness.writeValid"))suffix="|"+wrapperName.str()+(">"+modelName("fased_write_egress_valid"));
        if(ref==modelName("fased_egress_readiness.readValid"))suffix="|"+wrapperName.str()+(">"+modelName("fased_read_egress_resp.hValid"));
        if(ref==modelName("fased_read_buffer_deq.bits.data"))suffix="|"+wrapperName.str()+(">"+modelName("fased_read_egress_resp.tBits.data"));
        if(ref==modelName("fased_read_buffer_deq.bits.last"))suffix="|"+wrapperName.str()+(">"+modelName("fased_read_egress_resp.tBits.last"));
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

LogicalResult goldengate::addFASEDReadScheduler(CircuitOp circuit,std::string &error) {
  return runFASEDModelStage(circuit,error,addFASEDReadSchedulerOne);
}
