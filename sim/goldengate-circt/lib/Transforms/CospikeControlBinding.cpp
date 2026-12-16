// See LICENSE for license details.
#include "goldengate/CospikeControl.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/FIRRTLModuleEquivalence.h"
#include "goldengate/RetainedAnnotationLiterals.h"
#include "../Support/FIRRTLDriverRoutes.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Verifier.h"
#include <functional>
#include <set>
using namespace mlir;using namespace circt::firrtl;
namespace {
std::string suffix(unsigned i){return i?"_"+std::to_string(i):"";}
bool isCospike(DictionaryAttr row){auto cls=row?row.getAs<StringAttr>("class"):StringAttr{};auto widget=row?row.getAs<StringAttr>("widgetClass"):StringAttr{};return cls&&widget&&cls==goldengate::AnnotationClasses::BridgeIO&&widget=="firechip.goldengateimplementations.CospikeBridgeModule";}
}
LogicalResult goldengate::discoverCospikeControls(CircuitOp c,
    SmallVectorImpl<CospikeControlEntry> &result,std::string &error){
 auto reject=[&](StringRef why){error=why.str();return failure();};
 auto raw=c->getAttrOfType<ArrayAttr>("rawAnnotations");unsigned count=0;
 if(raw)for(auto attr:raw)if(isCospike(dyn_cast<DictionaryAttr>(attr)))++count;
 detail::DriverRoutes routes(c);SmallVector<CospikeControlEntry> entries;std::set<Operation*> selected;OpBuilder b(c.getContext());
 for(unsigned i=0;i<count;++i){
  auto adapter=routes.find("GGCospikeMCRFile"+suffix(i));auto meta=adapter?adapter->getAttrOfType<DictionaryAttr>("goldengate.cospikeEmptyControl"):DictionaryAttr{};
  auto address=meta?meta.getAs<IntegerAttr>("addressBits"):IntegerAttr{},ids=meta?meta.getAs<IntegerAttr>("idBits"):IntegerAttr{};
  if(!address||!ids||address.getValue().getBitWidth()>64||ids.getValue().getBitWidth()>64||address.getInt()<3||address.getInt()>63||ids.getInt()<1||uint64_t(ids.getInt())>uint64_t(INT32_MAX))return reject("Cospike control catalog needs each original empty endpoint and typed geometry");
  OwningOpRef<FModuleOp> expected;
  if(failed(buildCospikeEmptyControl(*c.getContext(),c.getLoc(),address.getInt(),ids.getInt(),adapter.getName(),i,expected,error)))return failure();
  if(!haveEquivalentFIRRTLModuleDefinitions(adapter,*expected))return reject("Cospike empty control differs from its complete source-shaped transport");
  selected.insert(adapter);entries.push_back({adapter,b.getStringAttr("CospikeBridgeModule_"+std::to_string(i)),b.getStringAttr("cospike_ctrl"+suffix(i)),unsigned(address.getInt()),unsigned(ids.getInt())});
 }
 for(auto m:c.getOps<FModuleLike>())if(m.getModuleName().starts_with("GGCospikeMCRFile")||m->hasAttr("goldengate.cospikeEmptyControl"))if(!selected.count(m.getOperation()))return reject("Cospike control catalog contains an orphan or noncanonical empty endpoint");
 result.assign(entries.begin(),entries.end());return success();
}
LogicalResult goldengate::validateCospikeControlInput(CircuitOp c,FModuleOp source,
    const CospikeControlEntry &entry,std::string &error){
 detail::DriverRoutes routes(c);auto top=routes.find(c.getName());auto clock=routes.port(top,"hostClock")?"hostClock":"clock",reset=routes.port(top,"hostReset")?"hostReset":"reset";
 SmallVector<InstanceOp> path;
 if(!routes.path(entry.adapter,path)||!routes.clocks(entry.adapter,clock,reset)||!routes.input(source,entry.portName.getValue(),entry.adapter,2)){error="Cospike control port must reach its unique original host-clocked empty endpoint";return failure();}
 return success();
}

LogicalResult goldengate::validateCospikeCPUControls(CircuitOp c,std::string &error) {
 auto reject=[&](StringRef why){error=why.str();return failure();};
 SmallVector<CospikeControlEntry> entries;
 if(failed(discoverCospikeControls(c,entries,error)))return failure();
 if(entries.empty())return reject("Cospike CPU driver has no empty control endpoint");
 detail::DriverRoutes routes(c);auto top=routes.find(c.getName());
 auto clock=routes.port(top,"hostClock")?"hostClock":"clock",reset=routes.port(top,"hostReset")?"hostReset":"reset";
 auto decoder=routes.find("GGControlAddressDecode"),writes=routes.find("GGControlWriteDispatch"),reads=routes.find("GGControlReadDispatch"),bresp=routes.find("GGControlWriteArbiter"),rresp=routes.find("GGControlReadArbiter"),writeWrapper=routes.find("GGControlWidgetWriteWrapper"),readWrapper=routes.find("GGControlReadDispatchWrapper");
 auto regions=decoder?decoder->getAttrOfType<ArrayAttr>("goldengate.controlRegions"):ArrayAttr{};
 auto wb=writeWrapper?writeWrapper->getAttrOfType<ArrayAttr>("goldengate.controlWriteBindings"):ArrayAttr{},rb=readWrapper?readWrapper->getAttrOfType<ArrayAttr>("goldengate.controlReadBindings"):ArrayAttr{};
 if(!regions||!wb||!rb)return reject("Cospike CPU control needs actual allocation and both request binding registries");
 for(auto module:{decoder,writes,reads,bresp,rresp,writeWrapper,readWrapper}) {
  SmallVector<InstanceOp> path;if(!module||!routes.path(module,path))return reject("Cospike CPU control helpers must each have one live path");
 }
 using Ref=circt::FieldRef;
 auto arg=[&](FModuleOp m,StringRef name)->Ref{auto i=routes.port(m,name);return i?getFieldRefFromValue(m.getArgument(*i)):Ref{};};
 auto field=[&](Ref value,Type type,StringRef name)->Ref{
  auto bundle=dyn_cast<BundleType>(type);if(!value||!bundle)return {};
  for(auto [i,e]:llvm::enumerate(bundle.getElements()))if(e.name==name)return value.getSubField(bundle.getFieldID(i));return {};
 };
 auto subtype=[&](Type type,StringRef name)->Type{auto bundle=dyn_cast<BundleType>(type);if(bundle)for(auto e:bundle.getElements())if(e.name==name)return e.type;return {};};
 auto trace=[&](Ref dest,Ref source){return dest&&source&&routes.trace(dest,source);};
 for(auto entry:entries) {
  SmallVector<InstanceOp> path;
  if(entry.idBits!=12||!routes.path(entry.adapter,path)||!routes.clocks(entry.adapter,clock,reset))return reject("Cospike CPU control endpoint has changed geometry, clock, reset or live instance count");
  unsigned slave=0,matches=0;
  for(auto [i,a]:llvm::enumerate(regions)) {
   auto row=dyn_cast<DictionaryAttr>(a);if(!row)return reject("Cospike CPU allocation has malformed region");
   if(row.getAs<StringAttr>("name")!=entry.widgetName)continue;
   auto size=row.getAs<IntegerAttr>("size"),index=row.getAs<IntegerAttr>("slave"),start=row.getAs<IntegerAttr>("start");
   if(!size||size.getInt()!=2||!index||index.getInt()!=int64_t(i)||!start||start.getInt()<0||uint64_t(start.getInt())>((uint64_t(1)<<entry.addressBits)-2))return reject("Cospike CPU needs its exact two-byte allocated region");
   slave=i;++matches;
  }
  if(matches!=1)return reject("Cospike CPU region is missing or duplicated");
  for(auto bindings:{wb,rb}) {
   unsigned n=0;for(auto a:bindings){auto row=dyn_cast<DictionaryAttr>(a);if(!row)return reject("Cospike CPU binding is malformed");if(row.getAs<StringAttr>("name")!=entry.widgetName)continue;auto index=row.getAs<IntegerAttr>("slave");if(row.getAs<StringAttr>("port")!=entry.portName||!index||index.getInt()!=slave)return reject("Cospike CPU binding differs from allocated endpoint");++n;}
   if(n!=1)return reject("Cospike CPU control request registry omits or aliases its endpoint");
  }
  auto nasti=entry.adapter.getPortType(2);auto endpoint=getFieldRefFromValue(entry.adapter.getArgument(2));bool ok=true;
  for(StringRef ch:{"aw","w"}) {
   auto type=subtype(nasti,ch),bitsType=subtype(type,"bits");auto channel=field(endpoint,nasti,ch),bits=field(channel,type,"bits");
   std::string prefix="slave_"+std::to_string(slave)+"_"+ch.str();
   ok &= trace(field(channel,type,"valid"),arg(writes,prefix+"_valid"));
   ok &= trace(arg(writes,prefix+"_ready"),field(channel,type,"ready"));
   if(auto bundle=dyn_cast<BundleType>(bitsType))for(auto e:bundle.getElements()) {
    bool dispatched=ch=="aw"?(e.name=="addr"||e.name=="len"||e.name=="id"):(e.name=="data"||e.name=="last");
    auto source=dispatched?arg(writes,prefix+"_bits_"+e.name.str()):arg(writeWrapper,"ctrl_write_dispatch_master_"+ch.str()+"_bits_"+e.name.str());
    ok &= trace(field(bits,bitsType,e.name),source);
   }else ok=false;
  }
  auto ar=subtype(nasti,"ar");auto arPort=routes.port(reads,"slave_"+std::to_string(slave)+"_ar");
  if(!arPort||reads.getPortType(*arPort)!=ar)ok=false;
  else routes.flatten(ar,field(endpoint,nasti,"ar"),getFieldRefFromValue(reads.getArgument(*arPort)),false,[&](Ref dest,Ref source){ok &= trace(dest,source);});
  for(StringRef ch:{"b","r"}) {
   auto helper=ch=="b"?bresp:rresp;auto type=subtype(nasti,ch),bitsType=subtype(type,"bits");auto channel=field(endpoint,nasti,ch),bits=field(channel,type,"bits");auto prefix="in_"+std::to_string(slave)+"_";
   ok &= trace(arg(helper,prefix+"valid"),field(channel,type,"valid"));
   ok &= trace(field(channel,type,"ready"),arg(helper,prefix+"ready"));
   if(auto bundle=dyn_cast<BundleType>(bitsType))for(auto e:bundle.getElements())ok &= trace(arg(helper,prefix+"bits_"+e.name.str()),field(bits,bitsType,e.name));else ok=false;
  }
  if(!ok)return reject("Cospike CPU control has a disconnected, aliased or changed AW/W/B/AR/R route");
 }
 return success();
}
