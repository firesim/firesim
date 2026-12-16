// See LICENSE for license details.
// Oracle: AXI4AddressTranslation.scala and FPGATop.scala region allocation.
// Uses the common FPGATop allocator for each constructor-sized guest AXI master.
// Maps two addresses into the platform host region; checks valid requests on the
// host clock independently of ready. All other AXI leaves pass through.
// Preserves inner state and pre-translation annotation identities. This is a
// stateless boundary; deinterleaving, buffering and LoadMem arbitration remain
// separate transforms. Reject unsupported allocation profiles before mutation.
#include "goldengate/FASEDAddressTranslation.h"
#include "mlir/IR/Builders.h"
#include "goldengate/HostMemoryGeometry.h"
#include "goldengate/FASEDHostStages.h"
#include <functional>
#include <map>
using namespace mlir;
using namespace circt::firrtl;

static LogicalResult translateHostModel(CircuitOp circuit,unsigned index,unsigned count,
    bool validateOnly,std::string &error) {
  unsigned hostAddrBits;
  if(failed(goldengate::getHostMemoryAddressBits(circuit,hostAddrBits,error)))return failure();
  goldengate::FASEDModelStage stage(index,count,false,validateOnly,
      "FASEDHostMemoryWrapper","FASEDAddressTranslationWrapper");
  std::string inputStorage=circuit.getName().str();StringRef inputName(inputStorage);
  StringRef wrapperName(stage.wrapper);auto helperName=stage.name("GGFASEDAddressTranslation");
  auto memoryName=stage.name("fased_host_mem");
  auto reject=[&](StringRef s){error=s.str();return failure();};
  auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if(!stage.accepts(circuit) || !raw)
    return reject("FASED translation requires active host memory and annotations");
  FModuleOp inner, engine;
  for(auto m:circuit.getOps<FModuleLike>()) {
    if(m.getModuleName()==wrapperName || m.getModuleName()==helperName)
      return reject("FASED translation module already exists");
    if(m.getModuleName()==inputName) inner=dyn_cast<FModuleOp>(m.getOperation());
    if(m.getModuleName()==stage.name("GGFASEDTokenEngine"))engine=dyn_cast<FModuleOp>(m.getOperation());
  }
  if(!inner || !engine)return reject("FASED translation requires the selected memory engine");
  auto key=engine->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor");
  auto geometry=stage.geometry(circuit);
  if(!key || !goldengate::validFASEDGeometry(geometry))
    return reject("FASED translation requires a valid constructor-sized memory allocation");
  goldengate::HostMemoryAllocation allocation;
  if(failed(goldengate::getHostMemoryAllocation(circuit,hostAddrBits,allocation,error)))return failure();
  if(allocation.constructors.size()!=count || allocation.constructors[index]!=key)
    return reject("FASED translation allocation differs from retained constructor order");
  auto &allocated=allocation.regions[allocation.constructorRegions[index]];
  auto region=allocated.name;uint64_t base=allocated.virtualBase,bound=allocated.virtualBound;
  const uint64_t hostCapacity=uint64_t(1)<<hostAddrBits;
  auto *ctx=circuit.getContext();OpBuilder b(ctx);auto loc=circuit.getLoc();
  auto uint=[&](unsigned w){return UIntType::get(ctx,w,false);};
  auto master=[&](unsigned addrBits){
    auto token=[&](ArrayRef<std::pair<StringRef,unsigned>> fs){
      SmallVector<BundleType::BundleElement> payload;
      for(auto [n,w]:fs)payload.push_back({b.getStringAttr(n),false,uint(w)});
      return BundleType::get(ctx,{{b.getStringAttr("ready"),true,uint(1)},
        {b.getStringAttr("valid"),false,uint(1)},
        {b.getStringAttr("bits"),false,BundleType::get(ctx,payload)}});
    };
    auto address=token({{"id",geometry.idBits},{"qos",4},{"prot",3},{"cache",4},{"lock",1},
      {"burst",2},{"size",3},{"len",8},{"addr",addrBits}});
    return BundleType::get(ctx,{{b.getStringAttr("aw"),false,address},
      {b.getStringAttr("w"),false,token({{"strb",8},{"last",1},{"data",64}})},
      {b.getStringAttr("b"),true,token({{"id",geometry.idBits},{"resp",2}})},
      {b.getStringAttr("ar"),false,address},
      {b.getStringAttr("r"),true,token({{"id",geometry.idBits},{"last",1},{"data",64},{"resp",2}})}});
  };
  auto inType=master(geometry.addrBits),outType=master(hostAddrBits);
  std::map<std::string,unsigned> old,copied;
  for(auto [i,p]:llvm::enumerate(inner.getPorts()))old[p.name.getValue().str()]=i;
  auto port=[&](StringRef n,Type t,Direction d){auto i=old.find(n.str());return i!=old.end()&&inner.getPortType(i->second)==t&&inner.getPortDirection(i->second)==d;};
  if(!port(memoryName,inType,Direction::Out) ||
      !port("hostClock",ClockType::get(ctx),Direction::In) ||
      !port("hostReset",uint(1),Direction::In))
    return reject("FASED translation needs exact memory, host clock and reset ports");
  bool used=false;circuit.walk([&](InstanceOp i){used|=i.getModuleName()==inputName;});
  if(used)return reject("FASED translation requires an uninstantiated top");

  if(validateOnly)return success();
  // Every model and shared allocation passed preflight before any mutation.
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  SmallVector<PortInfo> hp{{b.getStringAttr("clock"),ClockType::get(ctx),Direction::In},
    {b.getStringAttr("reset"),uint(1),Direction::In},
    {b.getStringAttr("in"),inType,Direction::In},
    {b.getStringAttr("out"),outType,Direction::Out}};
  auto helper=b.create<FModuleOp>(loc,b.getStringAttr(helperName),ConventionAttr::get(ctx,Convention::Internal),hp);
  helper->setAttr("goldengate.memoryRegion",b.getDictionaryAttr({
    b.getNamedAttr("name",region),b.getNamedAttr("virtualBase",b.getI64IntegerAttr(base)),
    b.getNamedAttr("virtualBound",b.getI64IntegerAttr(bound)),
    b.getNamedAttr("hostBase",b.getI64IntegerAttr(allocated.hostBase)),
    b.getNamedAttr("offset",b.getI64IntegerAttr(allocated.offset()))}));
  b.setInsertionPointToStart(helper.getBodyBlock());
  auto arg=[&](unsigned i){return helper.getBodyBlock()->getArgument(i);};
  auto field=[&](Value v,StringRef n)->Value{return b.create<SubfieldOp>(loc,v,n);};
  auto connect=[&](Value d,Value s){b.create<StrictConnectOp>(loc,d,s);};
  unsigned arithmeticBits=std::max(geometry.addrBits,hostAddrBits+1);
  auto constant=[&](uint64_t v)->Value{return b.create<ConstantOp>(loc,uint(arithmeticBits),APInt(arithmeticBits,v));};
  // Match maxHostAddr + (offset % maxHostAddr), including bases above the
  // physical address space and base zero. The final slice applies the wrap.
  int64_t offset=allocated.offset();
  uint64_t wrappedOffset=offset>=0?hostCapacity+uint64_t(offset)%hostCapacity:
      hostCapacity-uint64_t(-offset)%hostCapacity;
  auto shift=constant(wrappedOffset),lower=constant(base),upper=constant(bound);
  Value enabled=b.create<NotPrimOp>(loc,arg(1));
  SmallVector<std::pair<Value,Value>> bounds;
  for(auto ch:{"aw","w","b","ar","r"}) {
    bool request=StringRef(ch)=="aw"||StringRef(ch)=="w"||StringRef(ch)=="ar";
    Value in=field(arg(2),ch),out=field(arg(3),ch);
    connect(field(request?out:in,"valid"),field(request?in:out,"valid"));
    connect(field(request?in:out,"ready"),field(request?out:in,"ready"));
    auto bits=cast<BundleType>(cast<BundleType>(in.getType()).getElements()[2].type);
    for(auto f:bits.getElements()) {
      Value x=field(field(in,"bits"),f.name.getValue());
      Value y=field(field(out,"bits"),f.name.getValue());
      if(f.name=="addr") {
        Value sum=b.create<AddPrimOp>(loc,x,shift);
        connect(y,b.create<BitsPrimOp>(loc,sum,hostAddrBits-1,0));
        Value inactive=b.create<NotPrimOp>(loc,field(in,"valid"));
        bounds.push_back({b.create<OrPrimOp>(loc,inactive,b.create<LEQPrimOp>(loc,x,upper)),
                          b.create<OrPrimOp>(loc,inactive,b.create<GEQPrimOp>(loc,x,lower))});
      } else connect(request?y:x,request?x:y);
    }
  }
  // Preserve the oracle's AW bound, AR bound, AW base, AR base ordering.
  // The region name is literal diagnostic text, not a printf format argument.
  std::string diagnosticRegion;
  for (char c : region.getValue()) {
    diagnosticRegion += c;
    if (c == '%') diagnosticRegion += '%';
  }
  for(unsigned j=0;j<4;++j) {
    std::string msg=std::string(j%2?"AR":"AW")+" request address in memory region "+diagnosticRegion+
      (j<2?" exceeds region bound.":" is less than region base.");
    b.create<AssertOp>(loc,arg(0),j<2?bounds[j].first:bounds[j-2].second,enabled,msg,ValueRange{},"");
  }
  SmallVector<PortInfo> ports;
  for(auto p:inner.getPorts())if(p.name!=memoryName) {
    copied[p.name.getValue().str()]=ports.size();ports.push_back(p);
  }
  unsigned memoryIndex=ports.size();ports.push_back({b.getStringAttr(memoryName),outType,Direction::Out});
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper=b.create<FModuleOp>(loc,b.getStringAttr(wrapperName),inner.getConventionAttr(),ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim=b.create<InstanceOp>(loc,inner,"sim");
  auto translation=b.create<InstanceOp>(loc,helper,"translation");
  for(auto [n,i]:copied) {
    Value v=sim.getResult(old.at(n)),a=wrapper.getBodyBlock()->getArgument(i);
    bool input=inner.getPortDirection(old.at(n))==Direction::In;
    b.create<ConnectOp>(loc,input?v:a,input?a:v);
  }
  connect(translation.getResult(0),wrapper.getBodyBlock()->getArgument(copied.at("hostClock")));
  connect(translation.getResult(1),wrapper.getBodyBlock()->getArgument(copied.at("hostReset")));
  b.create<ConnectOp>(loc,translation.getResult(2),sim.getResult(old.at(memoryName)));
  b.create<ConnectOp>(loc,wrapper.getBodyBlock()->getArgument(memoryIndex),translation.getResult(3));
  std::string op="~"+inputName.str(),np="~"+wrapperName.str(),mp="|"+inputName.str()+">";
  std::function<Attribute(Attribute)> retarget=[&](Attribute a)->Attribute {
    if(auto s=dyn_cast<StringAttr>(a)) {
      auto v=s.getValue();if(v==op)return b.getStringAttr(np);
      if(!v.consume_front(op+"|"))return a;
      std::string suffix="|"+v.str();StringRef ref(suffix);
      if(ref.consume_front(mp)&&copied.count(ref.take_front(ref.find_first_of(".[")).str()))
        suffix.replace(0,mp.size(),"|"+wrapperName.str()+">");
      return b.getStringAttr(np+suffix);
    }
    if(auto xs=dyn_cast<ArrayAttr>(a)){SmallVector<Attribute> out;for(auto x:xs)out.push_back(retarget(x));return b.getArrayAttr(out);}
    if(auto xs=dyn_cast<DictionaryAttr>(a)){NamedAttrList out;for(auto x:xs)out.set(x.getName(),retarget(x.getValue()));return out.getDictionary(ctx);}
    return a;
  };
  circuit->setAttr("rawAnnotations",retarget(raw));circuit.setNameAttr(b.getStringAttr(wrapperName));
  return success();
}

LogicalResult goldengate::addFASEDAddressTranslation(CircuitOp circuit,std::string &error) {
  return runFASEDHostStage(circuit,error,[&](unsigned i,unsigned count,bool preflight){
    return translateHostModel(circuit,i,count,preflight,error);
  });
}
