// See LICENSE for license details.
// Complete ordered per-stream controls plus shared MCRFile. AXI transport
// beyond each controller is a separate, explicit integration boundary.
#include "goldengate/FPGAManagedStreamEngine.h"
#include "goldengate/FPGAManagedStream.h"
#include "goldengate/RegisterBankAXI.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/FIRRTLModuleEquivalence.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/OperationSupport.h"
#include "mlir/IR/Verifier.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/Support/MathExtras.h"
#include "llvm/Support/raw_ostream.h"
#include <functional>
#include <limits>
using namespace mlir;
using namespace circt::firrtl;
using goldengate::FPGAManagedStreamEngineParameters;
namespace {
constexpr llvm::StringLiteral metadataKey="goldengate.fpgaManagedStreamEngine";
constexpr llvm::StringLiteral bindingKey="goldengate.fpgaManagedStreamBinding";
const char *registerNames[]{"toHostPhysAddrHigh","toHostPhysAddrLow","bytesAvailable",
  "bytesConsumed","toHostStreamDoneInit","toHostStreamFlush","toHostStreamFlushDone"};
FModuleOp find(CircuitOp c,StringRef name) {
  for(auto m:c.getOps<FModuleOp>())if(m.getName()==name)return m;
  return {};
}
bool equivalent(FModuleOp expected,FModuleOp actual) {
  return goldengate::haveEquivalentFIRRTLModuleDefinitions(actual,expected);
}
OwningOpRef<ModuleOp> stage(CircuitOp c,CircuitOp &scope) {
  OwningOpRef<ModuleOp> root=ModuleOp::create(c.getLoc());OpBuilder b(c.getContext());
  b.setInsertionPointToStart(root->getBody());
  scope=b.create<CircuitOp>(c.getLoc(),b.getStringAttr("FPGAStreamStaging"));
  scope->setAttr("rawAnnotations",b.getArrayAttr({}));
  b.setInsertionPointToStart(scope.getBodyBlock());
  b.create<FModuleOp>(c.getLoc(),b.getStringAttr("FPGAStreamStaging"),
      ConventionAttr::get(c.getContext(),Convention::Internal),ArrayRef<PortInfo>{});
  return root;
}
LogicalResult generate(CircuitOp c,const FPGAManagedStreamEngineParameters &p,
    FModuleOp &host,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(!p.sinks.empty())return reject("FPGA-managed streams do not support FPGA-sunk streams");
  if(p.sources.empty()){host={};return success();}
  if(p.moduleName.empty()||StringRef(p.moduleName).contains('\0')||p.moduleName=="FPGAStreamStaging")
    return reject("FPGA-managed engine needs a nonempty unique module identity");
  if(p.controlAddressBits<3||p.controlAddressBits>63||!p.controlIDBits||
      p.controlIDBits>unsigned(std::numeric_limits<int32_t>::max()))
    return reject("FPGA-managed engine needs valid control address and ID geometry");
  uint64_t bytes=28*uint64_t(p.sources.size());
  if(p.sources.size()>((1u<<30)/28)||bytes>(uint64_t(1)<<p.controlAddressBits))
    return reject("FPGA-managed stream register bank exceeds its source or control address limits");
  llvm::StringSet<> names;
  for(auto &s:p.sources)
    if(s.name.empty()||StringRef(s.name).contains('\0')||!names.insert(s.name).second||s.widthBytes!=64)
      return reject("FPGA-managed sources need unique nonempty names and512-bit payloads");
  auto *ctx=c.getContext();OpBuilder b(ctx);auto loc=c.getLoc();
  SmallVector<FModuleOp> controllers;
  for(auto [i,s]:llvm::enumerate(p.sources)) {
    FModuleOp controller;
    if(failed(goldengate::materializeFPGAManagedStream(c,
        {p.moduleName+"Stream"+std::to_string(i),s.depth,p.peerToPeer},controller,error)))return failure();
    controllers.push_back(controller);
  }
  auto u=[&](unsigned w){return UIntType::get(ctx,w,false);};
  auto token=BundleType::get(ctx,{{b.getStringAttr("ready"),true,u(1)},
      {b.getStringAttr("valid"),false,u(1)},{b.getStringAttr("bits"),false,u(32)}});
  auto words=FVectorType::get(token,7*p.sources.size());
  auto mcr=BundleType::get(ctx,{{b.getStringAttr("read"),false,words},
      {b.getStringAttr("write"),true,words},{b.getStringAttr("wstrb"),true,u(4)}});
  SmallVector<PortInfo> ports{{b.getStringAttr("hostClock"),ClockType::get(ctx),Direction::In},
    {b.getStringAttr("hostReset"),u(1),Direction::In},
    {b.getStringAttr("mcr"),mcr,Direction::Out}};
  for(unsigned i=0;i<controllers.size();i++)
    ports.push_back({b.getStringAttr("streams_"+std::to_string(i)),controllers[i].getPortType(2),Direction::In});
  for(unsigned i=0;i<controllers.size();i++) {
    auto controllerPorts=controllers[i].getPorts();
    for(auto port:ArrayRef<PortInfo>(controllerPorts).drop_front(4)) {
      port.name=b.getStringAttr("dma_"+std::to_string(i)+"_"+port.name.str());ports.push_back(port);
    }
  }
  b.setInsertionPointToEnd(c.getBodyBlock());
  auto bank=b.create<FModuleOp>(loc,b.getStringAttr(p.moduleName+"Bank"),
      ConventionAttr::get(ctx,Convention::Internal),ports);
  SmallVector<Attribute> registers,sources;
  for(auto [i,s]:llvm::enumerate(p.sources)) {
    sources.push_back(b.getDictionaryAttr({b.getNamedAttr("name",b.getStringAttr(s.name)),
      b.getNamedAttr("depth",b.getI32IntegerAttr(s.depth)),b.getNamedAttr("widthBytes",b.getI32IntegerAttr(s.widthBytes))}));
    for(unsigned word=0;word<7;word++)
      registers.push_back(b.getDictionaryAttr({b.getNamedAttr("name",b.getStringAttr(s.name+"_"+registerNames[word])),
        b.getNamedAttr("offset",b.getI32IntegerAttr(4*(7*i+word))),
        b.getNamedAttr("readable",b.getBoolAttr(true)),b.getNamedAttr("writeable",b.getBoolAttr(word!=2&&word!=6))}));
  }
  bank->setAttr("goldengate.mmioRegisters",b.getArrayAttr(registers));
  b.setInsertionPointToStart(bank.getBodyBlock());auto args=bank.getBodyBlock()->getArguments();
  auto field=[&](Value v,StringRef n)->Value{return b.create<SubfieldOp>(loc,v,n);};
  auto slot=[&](Value v,StringRef n,unsigned i)->Value{return b.create<SubindexOp>(loc,field(v,n),i);};
  unsigned nextPort=3+controllers.size();
  for(unsigned i=0;i<controllers.size();i++) {
    auto instance=b.create<InstanceOp>(loc,controllers[i],"stream"+std::to_string(i));
    b.create<StrictConnectOp>(loc,instance.getResult(0),args[0]);
    b.create<StrictConnectOp>(loc,instance.getResult(1),args[1]);
    b.create<ConnectOp>(loc,instance.getResult(2),args[3+i]);
    for(unsigned word=0;word<7;word++) {
      b.create<ConnectOp>(loc,slot(args[2],"read",7*i+word),slot(instance.getResult(3),"read",word));
      b.create<ConnectOp>(loc,slot(instance.getResult(3),"write",word),slot(args[2],"write",7*i+word));
    }
    b.create<StrictConnectOp>(loc,field(instance.getResult(3),"wstrb"),field(args[2],"wstrb"));
    for(unsigned port=4;port<controllers[i].getNumPorts();port++,nextPort++) {
      bool input=controllers[i].getPortDirection(port)==Direction::In;
      b.create<StrictConnectOp>(loc,input?instance.getResult(port):args[nextPort],input?args[nextPort]:instance.getResult(port));
    }
  }
  if(failed(goldengate::materializeRegisterBankAXI(c,bank,p.controlAddressBits,p.controlIDBits,
      p.moduleName,p.moduleName+"MCRFile",host,error)))return failure();
  host->setAttr(metadataKey,b.getDictionaryAttr({b.getNamedAttr("sources",b.getArrayAttr(sources)),
    b.getNamedAttr("peerToPeer",b.getBoolAttr(p.peerToPeer)),
    b.getNamedAttr("controlAddressBits",b.getI32IntegerAttr(p.controlAddressBits)),
    b.getNamedAttr("controlIDBits",b.getI32IntegerAttr(p.controlIDBits))}));
  return success();
}
std::optional<unsigned> port(FModuleOp m,StringRef name) {
  for(auto [i,p]:llvm::enumerate(m.getPorts()))if(p.name==name)return i;
  return std::nullopt;
}
FModuleOp makeBinding(CircuitOp scope,FModuleOp inner,FModuleOp host,
    ArrayRef<unsigned> sources) {
  OpBuilder b(scope.getContext());auto loc=scope.getLoc();
  SmallVector<PortInfo> ports;SmallVector<unsigned> copied;
  for(auto [i,p]:llvm::enumerate(inner.getPorts()))if(!llvm::is_contained(sources,i)){ports.push_back(p);copied.push_back(i);}
  unsigned external=ports.size();
  auto hostPorts=host.getPorts();
  for(auto p:ArrayRef<PortInfo>(hostPorts).drop_front(2))if(!p.name.getValue().starts_with("streams_")) {
    p.name=b.getStringAttr("fpga_stream_"+p.name.str());ports.push_back(p);
  }
  b.setInsertionPointToEnd(scope.getBodyBlock());
  auto wrapper=b.create<FModuleOp>(loc,b.getStringAttr(host.getName().str()+"Wrapper"),inner.getConventionAttr(),ports);
  SmallVector<Attribute> names;
  for(auto i:sources)names.push_back(b.getStringAttr(inner.getPortName(i)));
  wrapper->setAttr(bindingKey,b.getDictionaryAttr({b.getNamedAttr("engine",b.getStringAttr(host.getName())),
    b.getNamedAttr("sourceModule",b.getStringAttr(inner.getName())),b.getNamedAttr("sourcePorts",b.getArrayAttr(names))}));
  b.setInsertionPointToStart(wrapper.getBodyBlock());auto args=wrapper.getBodyBlock()->getArguments();
  auto sim=b.create<InstanceOp>(loc,inner,"sim"),engine=b.create<InstanceOp>(loc,host,"streamEngine");
  for(auto [i,original]:llvm::enumerate(copied)) {
    bool input=inner.getPortDirection(original)==Direction::In;
    b.create<ConnectOp>(loc,input?sim.getResult(original):args[i],input?args[i]:sim.getResult(original));
    if(inner.getPortName(original)=="hostClock")b.create<StrictConnectOp>(loc,engine.getResult(0),args[i]);
    if(inner.getPortName(original)=="hostReset")b.create<StrictConnectOp>(loc,engine.getResult(1),args[i]);
  }
  for(auto [i,source]:llvm::enumerate(sources))
    b.create<ConnectOp>(loc,engine.getResult(3+i),sim.getResult(source));
  for(unsigned i=2;i<host.getNumPorts();i++)if(!host.getPortName(i).starts_with("streams_")) {
    bool input=host.getPortDirection(i)==Direction::In;
    b.create<ConnectOp>(loc,input?engine.getResult(i):args[external],input?args[external]:engine.getResult(i));external++;
  }
  return wrapper;
}
LogicalResult bindingInputs(CircuitOp c,FModuleOp inner,FModuleOp host,
    ArrayRef<StringRef> names,SmallVectorImpl<unsigned> &indices,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  auto clock=port(inner,"hostClock"),reset=port(inner,"hostReset");
  if(!clock||!reset||inner.getPortType(*clock)!=host.getPortType(0)||inner.getPortType(*reset)!=host.getPortType(1)||
      inner.getPortDirection(*clock)!=Direction::In||inner.getPortDirection(*reset)!=Direction::In)
    return reject("FPGA stream attachment needs host clock/reset");
  llvm::StringSet<> seen;
  for(auto [i,name]:llvm::enumerate(names)) {
    auto n=port(inner,name);
    if(!seen.insert(name).second||!n||inner.getPortType(*n)!=host.getPortType(3+i)||inner.getPortDirection(*n)!=Direction::Out)
      return reject("FPGA stream attachment needs unique outgoing Decoupled512 ports in catalog order");
    indices.push_back(*n);
  }
  for(auto p:inner.getPorts())if(p.name.getValue().starts_with("fpga_stream_"))
    return reject("FPGA stream attachment boundary already exists");
  return success();
}
} // namespace

LogicalResult goldengate::materializeFPGAManagedStreamEngine(CircuitOp c,
    const FPGAManagedStreamEngineParameters &p,FModuleOp &host,std::string &error) {
  CircuitOp scope;auto root=stage(c,scope);FModuleOp staged;
  if(failed(generate(scope,p,staged,error)))return failure();
  if(!staged){host={};return success();}
  if(failed(verify(*root))){error="FPGA stream engine staging produced invalid FIRRTL";return failure();}
  llvm::StringSet<> names;
  for(auto m:c.getOps<FModuleLike>())names.insert(m.getModuleName());
  SmallVector<FModuleOp> modules;
  for(auto m:scope.getOps<FModuleOp>())if(m.getName()!=scope.getName()) {
    if(!names.insert(m.getName()).second){error="FPGA stream engine module identity already exists";return failure();}
    modules.push_back(m);
  }
  for(auto m:modules)m->moveBefore(c.getBodyBlock(),c.getBodyBlock()->end());
  host=staged;return success();
}

LogicalResult goldengate::validateFPGAManagedStreamEngine(CircuitOp c,FModuleOp host,
    FPGAManagedStreamEngineParameters &parameters,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(!host||host->getParentOp()!=c)return reject("FPGA stream host must belong to its circuit");
  auto metadata=host->getAttrOfType<DictionaryAttr>(metadataKey);
  auto sources=metadata?metadata.getAs<ArrayAttr>("sources"):ArrayAttr();
  auto p2p=metadata?metadata.getAs<BoolAttr>("peerToPeer"):BoolAttr();
  auto addr=metadata?metadata.getAs<IntegerAttr>("controlAddressBits"):IntegerAttr();
  auto id=metadata?metadata.getAs<IntegerAttr>("controlIDBits"):IntegerAttr();
  auto integer=[](IntegerAttr n){return n&&!isa<BoolAttr>(n)&&n.getValue().getBitWidth()<=64&&n.getInt()>0&&uint64_t(n.getInt())<=std::numeric_limits<unsigned>::max();};
  if(!sources||sources.empty()||!p2p||!integer(addr)||!integer(id))return reject("FPGA stream host has malformed geometry");
  FPGAManagedStreamEngineParameters p;p.moduleName=host.getName().str();p.peerToPeer=p2p.getValue();p.controlAddressBits=addr.getInt();p.controlIDBits=id.getInt();
  for(auto row:sources) {
    auto d=dyn_cast<DictionaryAttr>(row);auto name=d?d.getAs<StringAttr>("name"):StringAttr();
    auto depth=d?d.getAs<IntegerAttr>("depth"):IntegerAttr(),width=d?d.getAs<IntegerAttr>("widthBytes"):IntegerAttr();
    if(!name||!integer(depth)||!integer(width))return reject("FPGA stream host has malformed source parameters");
    p.sources.push_back({name.getValue().str(),unsigned(depth.getInt()),unsigned(width.getInt())});
  }
  CircuitOp scope;auto root=stage(c,scope);FModuleOp expected;
  if(failed(generate(scope,p,expected,error)))return failure();
  for(auto module:scope.getOps<FModuleOp>())if(module.getName()!=scope.getName()) {
    auto actual=find(c,module.getName());
    if(!actual||!equivalent(module,actual))return reject("FPGA stream host, controller, queue or MCRFile differs from its live allocation");
  }
  parameters=std::move(p);return success();
}

LogicalResult goldengate::attachFPGAManagedStreamEngine(CircuitOp c,FModuleOp host,
    ArrayRef<StringRef> sourcePorts,std::string &error) {
  FPGAManagedStreamEngineParameters p;
  if(failed(validateFPGAManagedStreamEngine(c,host,p,error)))return failure();
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(sourcePorts.size()!=p.sources.size())return reject("FPGA stream port list differs from source allocation");
  auto inner=find(c,c.getName());auto raw=c->getAttrOfType<ArrayAttr>("rawAnnotations");
  if(!inner||inner==host||!raw)return reject("FPGA stream attachment needs an active top and retained annotations");
  for(auto module:c.getOps<FModuleLike>())
    if(module.getModuleName()==host.getName().str()+"Wrapper")
      return reject("FPGA stream attachment wrapper identity already exists");
  bool used=false;c.walk([&](InstanceOp i){used|=i.getModuleName()==inner.getName()||i.getModuleName()==host.getName();});
  if(used)return reject("FPGA stream attachment needs an uninstantiated top and host");
  SmallVector<unsigned> sources;
  if(failed(bindingInputs(c,inner,host,sourcePorts,sources,error)))return failure();
  auto wrapper=makeBinding(c,inner,host,sources);OpBuilder b(c.getContext());
  std::string old="~"+c.getName().str(),next="~"+wrapper.getName().str(),prefix="|"+inner.getName().str()+">";
  std::function<Attribute(Attribute)> retarget=[&](Attribute a)->Attribute {
    if(auto s=dyn_cast<StringAttr>(a)) {
      auto v=s.getValue();if(v==old)return b.getStringAttr(next);
      if(!v.consume_front(old+"|"))return a;
      std::string suffix="|"+v.str();StringRef local(suffix);
      if(local.consume_front(prefix)) {
        auto name=local.take_front(local.find_first_of(".["));
        auto n=port(inner,name);
        if(n&&!llvm::is_contained(sources,*n))suffix.replace(0,prefix.size(),"|"+wrapper.getName().str()+">");
      }
      return b.getStringAttr(next+suffix);
    }
    if(auto arr=dyn_cast<ArrayAttr>(a)){SmallVector<Attribute> out;for(auto v:arr)out.push_back(retarget(v));return b.getArrayAttr(out);}
    if(auto dict=dyn_cast<DictionaryAttr>(a)){SmallVector<NamedAttribute> out;for(auto v:dict)out.emplace_back(v.getName(),retarget(v.getValue()));return b.getDictionaryAttr(out);}
    return a;
  };
  c->setAttr("rawAnnotations",retarget(raw));c.setName(wrapper.getName());return success();
}

LogicalResult goldengate::validateFPGAManagedStreamEngineBinding(CircuitOp c,FModuleOp host,
    FPGAManagedStreamEngineParameters &parameters,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  FPGAManagedStreamEngineParameters p;
  if(failed(validateFPGAManagedStreamEngine(c,host,p,error)))return failure();
  auto wrapper=find(c,host.getName().str()+"Wrapper");
  auto binding=wrapper?wrapper->getAttrOfType<DictionaryAttr>(bindingKey):DictionaryAttr();
  auto innerName=binding?binding.getAs<StringAttr>("sourceModule"):StringAttr();
  auto sourceNames=binding?binding.getAs<ArrayAttr>("sourcePorts"):ArrayAttr();
  auto inner=innerName?find(c,innerName.getValue()):FModuleOp();
  if(!inner||!sourceNames||sourceNames.size()!=p.sources.size())return reject("FPGA stream header needs a bound source allocation");
  SmallVector<StringRef> names;
  for(auto a:sourceNames){auto s=dyn_cast<StringAttr>(a);if(!s)return reject("malformed FPGA stream source binding");names.push_back(s.getValue());}
  SmallVector<unsigned> indices;
  if(failed(bindingInputs(c,inner,host,names,indices,error)))return failure();
  CircuitOp scope;auto scratch=stage(c,scope);auto expected=makeBinding(scope,inner,host,indices);
  if(!equivalent(expected,wrapper))return reject("FPGA stream bound clock, source, control or DMA route differs");
  auto top=find(c,c.getName());if(!top)return reject("FPGA stream header needs an active module top");
  llvm::StringMap<unsigned> memo;llvm::StringSet<> active;bool recursive=false;
  std::function<unsigned(FModuleOp)> paths=[&](FModuleOp m) {
    auto key=m.getName();if(active.contains(key)){recursive=true;return 2u;}
    if(auto it=memo.find(key);it!=memo.end())return it->second;
    active.insert(key);unsigned n=m==host;
    for(auto instance:m.getOps<InstanceOp>())if(auto child=find(c,instance.getModuleName()))n=std::min(2u,n+paths(child));
    active.erase(key);memo[key]=n;return n;
  };
  if(paths(top)!=1||recursive)return reject("FPGA stream header needs exactly one live engine path");
  parameters=std::move(p);return success();
}

LogicalResult goldengate::prepareFPGAManagedStreamHeader(CircuitOp c,FModuleOp host,
    const ControlMMIORegion &region,unsigned widgetIndex,std::string &header,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  FPGAManagedStreamEngineParameters p;
  if(failed(validateFPGAManagedStreamEngineBinding(c,host,p,error)))return failure();
  uint64_t size=uint64_t(1)<<llvm::Log2_64_Ceil(28*p.sources.size()),limit=uint64_t(1)<<p.controlAddressBits;
  std::string widget="FPGAManagedStreamEngine_"+std::to_string(widgetIndex);
  if(widgetIndex>unsigned(std::numeric_limits<int32_t>::max())||region.name!=widget||region.size!=size||
      region.start%size||region.start>limit||size>limit-region.start)
    return reject("FPGA stream driver region differs from its aligned allocated control bank");
  auto raw=c->getAttrOfType<ArrayAttr>("rawAnnotations");if(!raw)return reject("FPGA stream header needs retained annotations");
  DictionaryAttr output;unsigned outputIndex=0;
  for(auto [i,a]:llvm::enumerate(raw)) {
    auto row=dyn_cast<DictionaryAttr>(a);auto cls=row?row.getAs<StringAttr>("class"):StringAttr();
    if(!cls)return reject("malformed FPGA stream header annotation");
    auto suffix=row.getAs<StringAttr>("fileSuffix");
    if(cls.getValue()==AnnotationClasses::OutputFile&&suffix&&suffix.getValue()==".const.h") {
      if(output)return reject("ambiguous FPGA stream driver header");output=row;outputIndex=i;
    }
  }
  auto body=output?output.getAs<StringAttr>("body"):StringAttr();
  if(!body||output.get("goldengate.fpgaManagedStreamHeader")||body.getValue().contains("new FPGAManagedStreamWidget("))
    return reject("FPGA stream driver needs one header without an existing constructor");
  auto quote=[](StringRef s) {
    std::string text="\"";for(unsigned char ch:s.bytes()) {
      if(ch=='"'||ch=='\\'){text+='\\';text+=char(ch);}
      else if(ch>=32&&ch<127)text+=char(ch);
      else {text+='\\';text+=char('0'+((ch>>6)&7));text+=char('0'+((ch>>3)&7));text+=char('0'+(ch&7));}
    }return text+'"';
  };
  std::string snippet;llvm::raw_string_ostream out(snippet);
  out<<"\n#ifdef GET_INCLUDES\n#include \"bridges/fpga_managed_stream.h\"\n#endif // GET_INCLUDES\n"
    "#ifdef GET_MANAGED_STREAM_CONSTRUCTOR\nregistry.add_widget(new FPGAManagedStreamWidget(\n  simif,\n  "<<widgetIndex<<",\n  args,\n  std::vector<FPGAManagedStreams::StreamParameters>{\n";
  for(auto [i,s]:llvm::enumerate(p.sources)) {
    uint64_t capacity=(uint64_t(1)<<llvm::Log2_32_Ceil(s.depth))*64;
    out<<"    FPGAManagedStreams::StreamParameters(std::string("<<quote(s.name)<<"), "<<capacity<<"U";
    for(unsigned word=0;word<7;word++)out<<", "<<region.start+4*(7*i+word)<<"ULL";
    out<<")"<<(i+1==p.sources.size()?"\n":",\n");
  }
  out<<"  }\n));\n#endif // GET_MANAGED_STREAM_CONSTRUCTOR\n";out.flush();
  OpBuilder b(c.getContext());NamedAttrList updated(output);updated.set("body",b.getStringAttr(body.getValue().str()+snippet));
  updated.set("goldengate.fpgaManagedStreamHeader",b.getBoolAttr(true));
  SmallVector<Attribute> rows(raw.begin(),raw.end());rows[outputIndex]=updated.getDictionary(c.getContext());
  c->setAttr("rawAnnotations",b.getArrayAttr(rows));header=std::move(snippet);return success();
}
