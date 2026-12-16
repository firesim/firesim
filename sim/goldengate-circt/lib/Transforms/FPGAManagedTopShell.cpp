// See LICENSE for license details.
// Pinned upstream FPGATop9db588 collects ordinary and peer engine DMA nodes.
// This entry point assembles the ordinary single-engine platform boundary.
#include "goldengate/FPGAManagedTopShell.h"
#include "goldengate/FPGAManagedControl.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/FPGAManagedControlRouting.h"
#include "goldengate/FPGAManagedStreamEngine.h"
#include "goldengate/FPGAManagedStreamFabric.h"
#include "goldengate/HostMemoryGeometry.h"
#include "goldengate/RetainedAnnotationLiterals.h"
#include "../Support/AllocatedMemoryInterface.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Verifier.h"
#include "llvm/ADT/DenseSet.h"
#include <map>
#include <set>
using namespace mlir;
using namespace circt::firrtl;
namespace {
using Routes=goldengate::detail::DriverRoutes;
using PhysicalShape=std::map<std::string,std::pair<unsigned,bool>>;
bool shape(Type type,std::string path,bool flip,PhysicalShape &out) {
  if(auto bundle=dyn_cast<BundleType>(type)) {
    for(auto field:bundle.getElements())if(!shape(field.type,path+"."+field.name.str(),flip^field.isFlip,out))return false;
    return true;
  }
  auto integer=dyn_cast<UIntType>(type);
  return integer&&integer.getWidth()&&out.emplace(path,std::make_pair(*integer.getWidth(),flip)).second;
}
bool samePhysicalType(Type actual,Type expected) {
  PhysicalShape a,b;return shape(actual,"",false,a)&&shape(expected,"",false,b)&&a==b;
}
bool passive(Type t) {
  if(auto u=dyn_cast<UIntType>(t))return u.getWidth().has_value();
  if(auto bundle=dyn_cast<BundleType>(t))return llvm::all_of(bundle.getElements(),[](auto f){return !f.isFlip&&passive(f.type);});
  if(auto vector=dyn_cast<FVectorType>(t))return passive(vector.getElementType());
  return false;
}
LogicalResult checkFabric(CircuitOp c,Routes &routes,unsigned sources,FModuleOp &fabric,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  for(auto m:c.getOps<FModuleOp>())if(m->hasAttr("goldengate.fpgaManagedFabric")) {
    if(fabric)return reject("FPGA shell needs one ordinary stream fabric");fabric=m;
  }
  SmallVector<InstanceOp> path;
  if(!fabric||!routes.path(fabric,path)||!routes.clocks(fabric))
    return reject("FPGA shell fabric needs a unique live host-clock path");
  auto attrs=fabric->getAttrOfType<DictionaryAttr>("goldengate.fpgaManagedFabric");
  auto integer=[&](StringRef name,unsigned &out,unsigned min,unsigned max) {
    auto attr=attrs?attrs.getAs<IntegerAttr>(name):IntegerAttr{};
    if(!attr||isa<BoolAttr>(attr)||attr.getValue().getBitWidth()>64||attr.getInt()<min||uint64_t(attr.getInt())>max)return false;
    out=unsigned(attr.getInt());return true;
  };
  goldengate::FPGAManagedStreamFabricOptions p;p.moduleName=fabric.getName().str();unsigned echo;
  if(!integer("sources",p.sources,1,UINT32_MAX)||p.sources!=sources||
      !integer("addressBits",p.addressBits,12,64)||!integer("physicalIDBits",p.physicalIDBits,1,30)||
      !integer("echoBits",echo,0,30)||echo)
    return reject("FPGA shell needs source-compatible physical DMA geometry without an external ID echo field");
  OwningOpRef<ModuleOp> root=ModuleOp::create(c.getLoc());OpBuilder b(c.getContext());
  b.setInsertionPointToStart(root->getBody());auto scope=b.create<CircuitOp>(c.getLoc(),b.getStringAttr("FPGAPlatformFabricCheck"));
  b.setInsertionPointToEnd(scope.getBodyBlock());b.create<FModuleOp>(c.getLoc(),b.getStringAttr("FPGAPlatformFabricCheck"),ConventionAttr::get(c.getContext(),Convention::Internal),ArrayRef<PortInfo>{});
  FModuleOp expected;
  if(failed(goldengate::materializeFPGAManagedStreamFabric(scope,p,expected,error)))return failure();
  for(auto m:scope.getOps<FModuleOp>())if(m.getName()!=scope.getName()) {
    auto actual=routes.find(m.getName());
    if(!actual||!goldengate::haveEquivalentFIRRTLModuleDefinitions(actual,m))
      return reject("FPGA shell stream fabric differs from its complete generated hardware");
  }
  return success();
}
} // namespace
LogicalResult goldengate::attachFPGAManagedTopShell(CircuitOp c,
    StringRef inputBoundary,FModuleOp control,FModuleOp engine,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(!c||inputBoundary.empty()||c.getName()!=inputBoundary||!control)
    return reject("FPGA shell requires the explicitly selected active boundary and live control/engine");
  Routes routes(c);auto inner=routes.find(inputBoundary);
  if(!inner)return reject("FPGA shell needs a concrete active boundary");
  for(auto module:c.getOps<FModuleLike>())if(module.getModuleName()=="FPGATop")
    return reject("FPGA shell needs a free FPGATop identity for every module kind");
  SmallVector<InstanceOp> path;
  if(!routes.path(inner,path)||!path.empty()||!routes.clocks(inner))
    return reject("FPGA shell boundary must be an uninstantiated host-clocked top");
  FPGAManagedControlRouterOptions controlGeometry;
  SmallVector<ControlMMIOWidget> widgets;SmallVector<ControlMMIORegion> regions;
  if(failed(validateFPGAManagedPlatformControl(c,control,engine,controlGeometry,widgets,regions,error)))return failure();
  FModuleOp fabric;
  if(engine) {
    FPGAManagedStreamEngineParameters streams;
    if(failed(validateFPGAManagedStreamEngineBinding(c,engine,streams,error))||
        failed(checkFabric(c,routes,streams.sources.size(),fabric,error)))return failure();
  }
  auto info=control->getAttrOfType<DictionaryAttr>("goldengate.fpgaManagedControlRouting");
  auto controlName=info.getAs<StringAttr>("masterPort").getValue();auto controlPort=routes.port(control,controlName);
  auto inputControl=routes.port(inner,controlName),streamPort=routes.port(inner,"fpga_managed");
  if(!controlPort||!inputControl||inner.getPortDirection(*inputControl)!=Direction::In||
      inner.getPortType(*inputControl)!=control.getPortType(*controlPort)||
      (inner!=control&&!routes.input(inner,controlName,control,*controlPort)))
    return reject("FPGA shell control port does not forward the complete allocated router");
  if(bool(streamPort)!=bool(engine))return reject("FPGA shell DMA endpoint differs from its actual stream engine selection");
  if(engine) {
    auto physical=fabric.getNumPorts()-1;
    if(inner.getPortDirection(*streamPort)!=Direction::Out||inner.getPortType(*streamPort)!=fabric.getPortType(physical)||
        !routes.output(inner.getArgument(*streamPort),fabric,physical))
      return reject("FPGA shell DMA port does not forward its complete live stream fabric");
  }
  bool memory;HostMemoryPlatformGeometry geometry;
  if(failed(getHostMemoryEnabled(c,memory,error))||failed(getHostMemoryPlatformGeometry(c,geometry,error)))return failure();
  if(memory) {
    std::string actual;if(failed(detail::validateAllocatedMemoryInterface(c,routes,actual,error)))return failure();
  }
  std::map<std::string,std::string> names{{"hostClock","clock"},{"hostReset","reset"},{controlName.str(),"ctrl"}};
  if(engine)names["fpga_managed"]="fpga_managed_axi4";
  SmallVector<std::string> ordered{"hostClock","hostReset",controlName.str()};
  for(unsigned i=0;memory&&i<geometry.connectedChannels;++i) {
    auto name="mem_"+std::to_string(i);auto index=routes.port(inner,name);
    if(!index||inner.getPortDirection(*index)!=Direction::Out||!samePhysicalType(inner.getPortType(*index),getHostMemoryChannelType(c.getContext(),geometry)))
      return reject("FPGA shell memory channels differ from negotiated physical geometry");
    names[name]=name;ordered.push_back(name);
  }
  if(engine)ordered.push_back("fpga_managed");
  const std::set<std::string> retainedClocks{"peekPokeBridge_clock","resetBridge_clock","ep_clock","ep_1_clock","ep_2_clock","tracerv_tiletrace_clock","ep_3_clock"};
  auto raw=c->getAttrOfType<ArrayAttr>("rawAnnotations");unsigned hostClock=0,hostReset=0;std::set<std::string> channelClocks;
  if(!raw)return reject("FPGA shell requires retained host/channel annotations");
  for(auto attr:raw) {
    auto row=dyn_cast<DictionaryAttr>(attr);auto cls=row?row.getAs<StringAttr>("class"):StringAttr{};
    if(!cls)return reject("FPGA shell annotations need well-formed classes");
    if(cls==AnnotationClasses::HostClockSource)return reject("FPGA shell host clock source already exists");
    if(cls==AnnotationClasses::HostClock||cls==AnnotationClasses::HostReset) {
      bool clock=cls==AnnotationClasses::HostClock;auto target=row.getAs<StringAttr>("target");
      if(!target||target.getValue()!="~"+inputBoundary.str()+"|"+inputBoundary.str()+">"+(clock?"hostClock":"hostReset"))
        return reject("FPGA shell host annotations must identify the actual platform inputs");
      (clock?hostClock:hostReset)++;
    }
    if(cls==AnnotationClasses::ChannelConnection)if(auto clock=row.getAs<StringAttr>("clock"))channelClocks.insert(clock.getValue().str());
  }
  if(hostClock!=1||hostReset!=1)return reject("FPGA shell needs one actual host clock/reset identity");
  auto channelAlias=[&](unsigned index) {
    Value value=inner.getArgument(index);llvm::DenseSet<Value> visited;
    while(value&&visited.insert(value).second) {
      auto module=cast<FModuleOp>(value.getParentBlock()->getParentOp());
      if(auto arg=dyn_cast<BlockArgument>(value)) {
        auto target="~"+c.getName().str()+"|"+module.getName().str()+">"+module.getPortName(arg.getArgNumber()).str();
        if(channelClocks.count(target))return true;
      }
      auto ref=routes.driver(module,getFieldRefFromValue(value));if(!ref||ref.getFieldID())return false;
      value=ref.getValue();auto result=dyn_cast<OpResult>(value);auto instance=result?dyn_cast<InstanceOp>(result.getOwner()):InstanceOp{};
      if(!instance)return false;auto child=routes.find(instance.getModuleName());if(!child||child.getPortDirection(result.getResultNumber())!=Direction::Out)return false;
      value=child.getArgument(result.getResultNumber());
    }
    return false;
  };
  std::set<std::string> portNames;
  for(auto [i,p]:llvm::enumerate(inner.getPorts())) {
    if(!portNames.insert(p.name.str()).second)return reject("FPGA shell has duplicate input port names");
    if(names.count(p.name.str()))continue;
    if(p.direction!=Direction::Out)return reject("FPGA shell would hide a platform input");
    if(isa<ClockType>(p.type)) {
      if(!retainedClocks.count(p.name.str())&&!channelAlias(i))return reject("FPGA shell would hide an unidentified clock output");
    } else if(!(p.name.getValue().starts_with("blockdev_")||p.name.getValue().starts_with("fased_")||p.name.getValue().starts_with("ctrl_"))||!passive(p.type))
      return reject("FPGA shell would hide an unsupported diagnostic or protocol output");
  }
  SmallVector<PortInfo> ports;SmallVector<unsigned> inputs;
  for(auto &name:ordered) {
    auto index=routes.port(inner,name);if(!index)return reject("FPGA shell is missing a public platform port");
    auto p=inner.getPorts()[*index];p.name=StringAttr::get(c.getContext(),names.at(name));ports.push_back(p);inputs.push_back(*index);
  }
  for(unsigned i=geometry.connectedChannels;memory&&i<geometry.channels;++i) {
    auto p=ports[3];p.name=StringAttr::get(c.getContext(),"mem_"+std::to_string(i));ports.insert(engine?ports.end()-1:ports.end(),p);
  }
  OpBuilder b(c.getContext());auto loc=c.getLoc();b.setInsertionPointToEnd(c.getBodyBlock());
  auto top=b.create<FModuleOp>(loc,b.getStringAttr("FPGATop"),inner.getConventionAttr(),ports);b.setInsertionPointToStart(top.getBodyBlock());auto sim=b.create<InstanceOp>(loc,inner,"sim");
  for(auto [i,input]:llvm::enumerate(inputs)) {
    unsigned output=engine&&i+1==inputs.size()?ports.size()-1:i;auto p=ports[output];Value a=top.getArgument(output),v=sim.getResult(input);
    b.create<ConnectOp>(loc,p.direction==Direction::In?v:a,p.direction==Direction::In?a:v);
  }
  auto field=[&](Value value,StringRef name)->Value{return b.create<SubfieldOp>(loc,value,name);};
  for(unsigned i=geometry.connectedChannels;memory&&i<geometry.channels;++i) {
    auto index=3+i;
    for(StringRef channel:{"aw","w","ar","b","r"}) {
      bool response=channel=="b"||channel=="r";auto bus=field(top.getArgument(index),channel);
      b.create<StrictConnectOp>(loc,field(bus,response?"ready":"valid"),b.create<ConstantOp>(loc,UIntType::get(c.getContext(),1),APInt(1,0)));
      if(!response){auto bits=field(bus,"bits");b.create<ConnectOp>(loc,bits,b.create<InvalidValueOp>(loc,bits.getType()));}
    }
  }
  const std::string old="~"+inputBoundary.str(),next="~FPGATop",prefix="|"+inputBoundary.str()+">";
  std::function<Attribute(Attribute)> retarget=[&](Attribute attr)->Attribute {
    if(auto text=dyn_cast<StringAttr>(attr)) {
      auto value=text.getValue();if(value==old)return b.getStringAttr(next);if(!value.consume_front(old+"|"))return attr;
      std::string suffix="|"+value.str();StringRef ref(suffix);
      if(ref.consume_front(prefix)){auto root=ref.take_front(ref.find_first_of(".["));auto found=names.find(root.str());if(found!=names.end())suffix="|FPGATop>"+found->second+ref.drop_front(root.size()).str();}
      return b.getStringAttr(next+suffix);
    }
    if(auto array=dyn_cast<ArrayAttr>(attr)){SmallVector<Attribute> values;for(auto value:array)values.push_back(retarget(value));return b.getArrayAttr(values);}
    if(auto dict=dyn_cast<DictionaryAttr>(attr)){NamedAttrList values;for(auto value:dict)values.set(value.getName(),isRetainedAnnotationLiteral(value.getName().getValue())?value.getValue():retarget(value.getValue()));return values.getDictionary(c.getContext());}
    return attr;
  };
  auto transferred=cast<ArrayAttr>(retarget(raw));SmallVector<Attribute> annotations(transferred.begin(),transferred.end());
  annotations.push_back(b.getDictionaryAttr({b.getNamedAttr("class",b.getStringAttr(AnnotationClasses::HostClockSource)),b.getNamedAttr("target",b.getStringAttr("~FPGATop|FPGATop>clock"))}));
  c->setAttr("rawAnnotations",b.getArrayAttr(annotations));c.setName("FPGATop");return success();
}
