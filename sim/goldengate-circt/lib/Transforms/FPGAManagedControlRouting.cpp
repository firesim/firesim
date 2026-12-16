// See LICENSE for license details.
// Widget.scala HasWidgets.genCtrlIO: zip actual widget control ports with the
// completely allocated NastiRouter slaves, retaining the full channel types.
#include "goldengate/FPGAManagedControlRouting.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/FIRRTLModuleEquivalence.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/OperationSupport.h"
#include "mlir/IR/Verifier.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/ADT/StringSet.h"
#include <functional>
#include <map>
using namespace mlir;
using namespace circt::firrtl;
namespace {
FModuleOp find(CircuitOp c,StringRef name){for(auto m:c.getOps<FModuleOp>())if(m.getName()==name)return m;return {};}
bool equivalent(FModuleOp actual,FModuleOp expected){
  return goldengate::haveEquivalentFIRRTLModuleDefinitions(actual,expected);
}
OwningOpRef<ModuleOp> seed(MLIRContext *ctx,Location loc){
  auto root=OwningOpRef<ModuleOp>(ModuleOp::create(loc));OpBuilder b(ctx);b.setInsertionPointToStart(root->getBody());
  auto c=b.create<CircuitOp>(loc,b.getStringAttr("RoutingValidationSeed"));b.setInsertionPointToEnd(c.getBodyBlock());
  b.create<FModuleOp>(loc,b.getStringAttr("RoutingValidationSeed"),ConventionAttr::get(ctx,Convention::Internal),ArrayRef<PortInfo>{});
  return root;
}
// Build a definition only. All validation is read-only and precedes mutation.
LogicalResult buildWrapper(CircuitOp c,FModuleOp source,FModuleOp router,
    ArrayRef<goldengate::ControlMMIORegion> regions,ArrayRef<goldengate::ControlWidgetPort> widgets,
    const goldengate::FPGAManagedControlRoutingOptions &p,FModuleOp &wrapper,std::string &error){
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(!source||source==router||p.wrapperName.empty()||p.masterPort.empty()||p.unboundPrefix.empty())return reject("FPGA control routing needs a source top and nonempty boundary names");
  for(auto m:c.getOps<FModuleLike>())if(m.getModuleName()==p.wrapperName)return reject("FPGA control routing wrapper name collides");
  std::map<std::string,unsigned> ports,allocated,bound;
  for(auto [i,port]:llvm::enumerate(source.getPorts()))ports[port.name.getValue().str()]=i;
  auto clock=ports.find("hostClock"),reset=ports.find("hostReset");
  auto *ctx=c.getContext();OpBuilder b(ctx);auto loc=c.getLoc();auto bit=UIntType::get(ctx,1);
  if(clock==ports.end()||reset==ports.end()||source.getPortType(clock->second)!=ClockType::get(ctx)||source.getPortType(reset->second)!=bit||source.getPortDirection(clock->second)!=Direction::In||source.getPortDirection(reset->second)!=Direction::In)
    return reject("FPGA control routing needs exact source host clock/reset");
  for(auto [i,r]:llvm::enumerate(regions))allocated[r.name.str()]=i;
  llvm::StringSet<> consumed;
  for(auto widget:widgets){
    auto region=allocated.find(widget.widget),port=ports.find(widget.port);
    if(widget.widget.empty()||widget.port.empty()||region==allocated.end()||port==ports.end()||
        !consumed.insert(widget.port).second||!bound.emplace(widget.widget,port->second).second)
      return reject("FPGA control routing needs unique allocated widget and source port identities");
    if(source.getPortDirection(port->second)!=Direction::In||source.getPortType(port->second)!=router.getPortType(3+region->second))return reject("FPGA control routing widget has a different complete Nasti type");
  }
  if(widgets.empty()||(!p.allowUnbound&&widgets.size()!=regions.size()))return reject("FPGA control routing requires all allocated widget ports unless unbound lanes are explicit");
  SmallVector<PortInfo> outer;std::map<unsigned,unsigned> copied;
  llvm::StringSet<> outerNames;
  for(auto [i,port]:llvm::enumerate(source.getPorts()))if(!consumed.contains(port.name.getValue())){copied[i]=outer.size();outerNames.insert(port.name.getValue());outer.push_back(port);}
  if(!outerNames.insert(p.masterPort).second)return reject("FPGA control routing master port collides");
  unsigned masterIndex=outer.size();outer.push_back({b.getStringAttr(p.masterPort),router.getPortType(2),Direction::In});
  std::map<unsigned,unsigned> unbound;
  for(unsigned i=0;i<regions.size();++i)if(!bound.count(regions[i].name.str())){
    auto name=p.unboundPrefix+std::to_string(i);if(!outerNames.insert(name).second)return reject("FPGA control routing unbound port collides");
    unbound[i]=outer.size();outer.push_back({b.getStringAttr(name),router.getPortType(3+i),Direction::Out});
  }
  b.setInsertionPointToEnd(c.getBodyBlock());auto host=b.create<FModuleOp>(loc,b.getStringAttr(p.wrapperName),source.getConventionAttr(),outer);
  SmallVector<Attribute> bindings;
  for(auto [name,index]:allocated){auto it=bound.find(name);if(it!=bound.end())bindings.push_back(b.getDictionaryAttr({b.getNamedAttr("name",b.getStringAttr(name)),b.getNamedAttr("port",source.getPortNames()[it->second]),b.getNamedAttr("slave",b.getI32IntegerAttr(index))}));}
  host->setAttr("goldengate.fpgaManagedControlRouting",b.getDictionaryAttr({b.getNamedAttr("sourceModule",b.getStringAttr(source.getName())),b.getNamedAttr("routerModule",b.getStringAttr(router.getName())),b.getNamedAttr("masterPort",b.getStringAttr(p.masterPort)),b.getNamedAttr("unboundPrefix",b.getStringAttr(p.unboundPrefix)),b.getNamedAttr("allowUnbound",b.getBoolAttr(p.allowUnbound)),b.getNamedAttr("bindings",b.getArrayAttr(bindings))}));
  b.setInsertionPointToStart(host.getBodyBlock());auto sim=b.create<InstanceOp>(loc,source,"sim"),route=b.create<InstanceOp>(loc,router,"router");
  for(auto [inner,outer]:copied){Value a=host.getArgument(outer),v=sim.getResult(inner);b.create<ConnectOp>(loc,source.getPortDirection(inner)==Direction::In?v:a,source.getPortDirection(inner)==Direction::In?a:v);}
  b.create<StrictConnectOp>(loc,route.getResult(0),host.getArgument(copied.at(clock->second)));b.create<StrictConnectOp>(loc,route.getResult(1),host.getArgument(copied.at(reset->second)));
  b.create<ConnectOp>(loc,route.getResult(2),host.getArgument(masterIndex));
  for(auto [name,index]:allocated){auto it=bound.find(name);if(it!=bound.end())b.create<ConnectOp>(loc,sim.getResult(it->second),route.getResult(3+index));else b.create<ConnectOp>(loc,host.getArgument(unbound.at(index)),route.getResult(3+index));}
  wrapper=host;return success();
}
} // namespace

LogicalResult goldengate::validateFPGAManagedControlRouter(CircuitOp c,FModuleOp router,
    FPGAManagedControlRouterOptions &options,SmallVectorImpl<ControlMMIORegion> &regions,std::string &error){
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(!router||router->getParentOp()!=c)return reject("FPGA control router definition is missing from this circuit");
  auto address=router->getAttrOfType<IntegerAttr>("goldengate.controlAddressBits"),ids=router->getAttrOfType<IntegerAttr>("goldengate.controlIDBits");
  auto rows=router->getAttrOfType<ArrayAttr>("goldengate.controlRegions");
  if(!address||!ids||address.getInt()<1||address.getInt()>64||ids.getInt()<1||ids.getInt()>30||!rows)return reject("FPGA control router allocation or geometry metadata is invalid");
  FPGAManagedControlRouterOptions p{router.getName().str(),unsigned(address.getInt()),unsigned(ids.getInt())};SmallVector<ControlMMIORegion> actual;
  for(auto [i,a]:llvm::enumerate(rows)){
    auto row=dyn_cast<DictionaryAttr>(a);auto name=row?row.getAs<StringAttr>("name"):StringAttr{};auto start=row?row.getAs<IntegerAttr>("start"):IntegerAttr{},size=row?row.getAs<IntegerAttr>("size"):IntegerAttr{},slave=row?row.getAs<IntegerAttr>("slave"):IntegerAttr{};
    if(!name||!start||!size||!slave||start.getValue().getBitWidth()!=64||size.getValue().getBitWidth()!=64||slave.getInt()!=int64_t(i))return reject("FPGA control router regions need complete ordered unsigned 64-bit bounds");
    actual.push_back({name.getValue(),start.getValue().getZExtValue(),size.getValue().getZExtValue()});
  }
  auto root=seed(c.getContext(),c.getLoc());auto scope=*root->getOps<CircuitOp>().begin();FModuleOp expected;
  if(failed(materializeFPGAManagedControlRouter(scope,p,actual,expected,error)))return failure();
  auto endpoint=find(c,p.moduleName+"Error"),expectedEndpoint=find(scope,p.moduleName+"Error");
  if(!endpoint||!equivalent(router,expected)||!equivalent(endpoint,expectedEndpoint))return reject("FPGA control router or error endpoint differs from its complete implemented definition");
  options=std::move(p);regions.assign(actual.begin(),actual.end());return success();
}

LogicalResult goldengate::attachFPGAManagedControlRouter(CircuitOp c,FModuleOp router,
    ArrayRef<ControlWidgetPort> widgets,const FPGAManagedControlRoutingOptions &p,FModuleOp &wrapper,std::string &error){
  auto reject=[&](StringRef why){error=why.str();return failure();};
  FPGAManagedControlRouterOptions routerOptions;SmallVector<ControlMMIORegion> regions;
  if(failed(validateFPGAManagedControlRouter(c,router,routerOptions,regions,error)))return failure();
  auto source=find(c,c.getName());auto raw=c->getAttrOfType<ArrayAttr>("rawAnnotations");if(!source||!raw)return reject("FPGA control routing needs an active source top and retained annotations");
  bool used=false;c.walk([&](InstanceOp i){used|=i.getModuleName()==source.getName()||i.getModuleName()==router.getName();});
  if(used)return reject("FPGA control routing source top and router must be uninstantiated");
  OwningOpRef<CircuitOp> staged(cast<CircuitOp>(c->clone()));FModuleOp host;
  if(failed(buildWrapper(*staged,find(*staged,source.getName()),find(*staged,router.getName()),regions,widgets,p,host,error)))return failure();
  OpBuilder b(c.getContext());std::string oldPrefix="~"+c.getName().str(),newPrefix="~"+p.wrapperName,modulePrefix="|"+source.getName().str()+">";llvm::StringSet<> copied;
  for(auto port:source.getPorts())copied.insert(port.name.getValue());for(auto widget:widgets)copied.erase(widget.port);
  std::function<Attribute(Attribute)> retarget=[&](Attribute attr)->Attribute{
    if(auto value=dyn_cast<StringAttr>(attr)){
      auto text=value.getValue();if(text==oldPrefix)return b.getStringAttr(newPrefix);if(!text.consume_front(oldPrefix+"|"))return attr;
      std::string suffix="|"+text.str();StringRef ref(suffix);if(ref.consume_front(modulePrefix)){
        auto name=ref.take_front(ref.find_first_of(".["));if(copied.contains(name))suffix.replace(0,modulePrefix.size(),"|"+p.wrapperName+">");
      }return b.getStringAttr(newPrefix+suffix);
    }
    if(auto array=dyn_cast<ArrayAttr>(attr)){SmallVector<Attribute> values;for(auto a:array)values.push_back(retarget(a));return b.getArrayAttr(values);}
    if(auto dict=dyn_cast<DictionaryAttr>(attr)){NamedAttrList values;for(auto item:dict){auto name=item.getName().getValue();bool literal=name=="widgetConstructorKey"||name=="clockInfo"||name=="channelMapping"||name=="globalName"||name=="localName"||name=="channelName"||name=="body"||name=="format"||name=="name";values.set(item.getName(),literal?item.getValue():retarget(item.getValue()));}return values.getDictionary(c.getContext());}
    return attr;
  };
  staged->setName(p.wrapperName);staged->getOperation()->setAttr("rawAnnotations",retarget(raw));
  if(failed(verify(*staged)))return reject("FPGA control routing produced invalid staged FIRRTL");
  host->moveBefore(c.getBodyBlock(),c.getBodyBlock()->end());c->setAttr("rawAnnotations",staged->getOperation()->getAttr("rawAnnotations"));c.setName(p.wrapperName);wrapper=host;return success();
}

LogicalResult goldengate::validateFPGAManagedControlRouting(CircuitOp c,FModuleOp wrapper,bool requireComplete,std::string &error){
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(!wrapper||wrapper->getParentOp()!=c)return reject("FPGA control routing wrapper is missing from this circuit");
  auto info=wrapper->getAttrOfType<DictionaryAttr>("goldengate.fpgaManagedControlRouting");
  auto sourceName=info?info.getAs<StringAttr>("sourceModule"):StringAttr{},routerName=info?info.getAs<StringAttr>("routerModule"):StringAttr{},master=info?info.getAs<StringAttr>("masterPort"):StringAttr{},prefix=info?info.getAs<StringAttr>("unboundPrefix"):StringAttr{};auto partial=info?info.getAs<BoolAttr>("allowUnbound"):BoolAttr{};auto bindings=info?info.getAs<ArrayAttr>("bindings"):ArrayAttr{};
  if(!sourceName||!routerName||!master||!prefix||!partial||!bindings)return reject("FPGA control routing metadata is incomplete");
  auto source=find(c,sourceName.getValue()),router=find(c,routerName.getValue());FPGAManagedControlRouterOptions routerOptions;SmallVector<ControlMMIORegion> regions;
  if(failed(validateFPGAManagedControlRouter(c,router,routerOptions,regions,error)))return failure();
  if(requireComplete&&bindings.size()!=regions.size())return reject("FPGA control routing still exposes unbound allocated widgets");
  SmallVector<ControlWidgetPort> widgets;
  for(auto attr:bindings){auto row=dyn_cast<DictionaryAttr>(attr);auto name=row?row.getAs<StringAttr>("name"):StringAttr{},port=row?row.getAs<StringAttr>("port"):StringAttr{};auto slave=row?row.getAs<IntegerAttr>("slave"):IntegerAttr{};
    if(!name||!port||!slave||slave.getInt()<0||uint64_t(slave.getInt())>=regions.size()||regions[slave.getInt()].name!=name.getValue())return reject("FPGA control routing binding identity differs from allocated slave order");widgets.push_back({name.getValue().str(),port.getValue().str()});
  }
  // Recreate the complete routing wrapper over the same unchanged definitions
  // on a clone, retaining original symbols for exact SSA comparison.
  OwningOpRef<CircuitOp> staged(cast<CircuitOp>(c->clone()));auto prior=find(*staged,wrapper.getName());prior.erase();FModuleOp expected;
  if(failed(buildWrapper(*staged,find(*staged,sourceName.getValue()),find(*staged,routerName.getValue()),regions,widgets,{wrapper.getName().str(),master.getValue().str(),prefix.getValue().str(),partial.getValue()},expected,error)))return failure();
  if(!equivalent(wrapper,expected))return reject("FPGA control routing clock, reset, master or slave SSA differs");
  auto top=find(c,c.getName());if(!top)return reject("FPGA control routing has no active top");
  auto countTo=[&](FModuleOp target){
    llvm::StringMap<unsigned> memo;llvm::StringSet<> active;bool recursive=false;
    std::function<unsigned(FModuleOp)> paths=[&](FModuleOp m){auto name=m.getName();if(active.contains(name)){recursive=true;return 2u;}if(auto it=memo.find(name);it!=memo.end())return it->second;active.insert(name);unsigned count=m==target;for(auto i:m.getOps<InstanceOp>())if(auto child=find(c,i.getModuleName()))count=std::min(2u,count+paths(child));active.erase(name);memo[name]=count;return count;};
    auto count=paths(top);return recursive?2u:count;
  };
  if(countTo(wrapper)!=1||countTo(router)!=1||countTo(source)!=1)return reject("FPGA control routing needs one live wrapper, source and router instance path");
  return success();
}
