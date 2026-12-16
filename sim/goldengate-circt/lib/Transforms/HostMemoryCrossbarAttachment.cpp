// See LICENSE for license details.
// Attach before host arbitration: each physical output must retain its own
// AW/AR arbitration and response queues. Existing target/bridge state stays in
// the buffered translated boundary, including the expanded Print attachment.
#include "goldengate/HostMemoryCrossbar.h"
#include "goldengate/FIRRTLModuleEquivalence.h"
#include "goldengate/RetainedAnnotationTargets.h"
#include "mlir/IR/OwningOpRef.h"
#include "mlir/IR/Verifier.h"
#include "goldengate/FASEDGeometry.h"
#include "goldengate/FASEDHostStages.h"
#include "goldengate/HostMemoryGeometry.h"
#include "mlir/IR/Builders.h"
#include <functional>
#include <map>
#include <optional>
#include <set>
using namespace mlir;
using namespace circt::firrtl;

LogicalResult goldengate::attachHostMemoryCrossbar(CircuitOp circuit,
    const HostMemoryCrossbarOptions &options, std::string &error) {
  for(auto module:circuit.getOps<FModuleOp>())if(module.getName().starts_with("GGFASEDTokenEngine_")) {
    error="multiple FASED host-memory source arbitration is unsupported";return failure();
  }

  auto reject=[&](StringRef message){error=message.str();return failure();};
  unsigned hostBits;
  if(failed(getHostMemoryAddressBits(circuit,hostBits,error)))return failure();
  if(options.channels<1||options.channels>4||options.channelAddressBits<12||
      options.channelAddressBits>60||options.channelIDBits<(options.idSpace?1u:5u)||options.channelIDBits>16||
      !options.fasedMaxFlightPerID||options.fasedMaxFlightPerID>65536||
      hostBits!=options.channelAddressBits+llvm::Log2_64_Ceil(options.channels))
    return reject("host crossbar attachment requires matching negotiated channel geometry");
  StringRef oldName=circuit.getName();
  bool print=oldName=="GGPrintLoadMemWrapper";
  if(!print&&oldName!="GGFASEDAddressTranslationWrapper")
    return reject("host crossbar attachment requires the buffered translation or Print LoadMem boundary");
  constexpr StringLiteral newName="GGHostMemoryCrossbarWrapper";
  FModuleOp inner,owner,buffer,engine,loadEngine;
  unsigned engines=0;
  for(auto module:circuit.getOps<FModuleLike>()) {
    StringRef name=module.getModuleName();
    if(name==newName||name=="GGHostMemoryCrossbar"||name.starts_with("GGHostXbar"))
      return reject("host crossbar attachment module names already exist");
    auto m=dyn_cast<FModuleOp>(module.getOperation());if(!m)continue;
    if(name==oldName)inner=m;
    if(name=="GGFASEDAddressTranslationWrapper")owner=m;
    if(name=="GGFASEDHostMemoryBuffer")buffer=m;
    if(name=="GGPrintLoadMemEngine")loadEngine=m;
    if(auto key=m->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor"))
      if(goldengate::getFASEDEffectiveEdge(circuit, key)){engine=m;++engines;}
  }
  auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if(!inner||!owner||!buffer||!engine||engines!=1||engine.getName()!="GGFASEDTokenEngine"||!raw)
    return reject("host crossbar attachment requires one retained FASED engine, buffer and annotations");
  auto key=engine->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor");
  auto widths=key.getAs<DictionaryAttr>("axi4Widths"),edge=goldengate::getFASEDEffectiveEdge(circuit, key);
  auto positive=[](DictionaryAttr d,StringRef name)->uint64_t {
    auto x=d?d.getAs<IntegerAttr>(name):IntegerAttr();
    return x&&x.getValue().getBitWidth()<=64&&x.getInt()>0?uint64_t(x.getInt()):0;
  };
  auto geometry=getFASEDGeometry(circuit);
  if(!validFASEDGeometry(geometry)||positive(widths,"addrBits")!=geometry.addrBits||
      positive(widths,"dataBits")!=64||positive(widths,"idBits")!=4||
      !positive(edge,"maxReadTransfer")||!positive(edge,"maxFlight")||
      positive(edge,"idReuse")!=options.fasedMaxFlightPerID)
    return reject("host crossbar attachment requires the matching 64-bit sixteen-ID FASED constructor");
  auto *ctx=circuit.getContext();OpBuilder b(ctx);auto loc=circuit.getLoc();
  auto u=[&](unsigned n){return UIntType::get(ctx,n,false);};
  auto token=[&](ArrayRef<std::pair<StringRef,unsigned>> fields) {
    SmallVector<BundleType::BundleElement> es;
    for(auto [name,width]:fields)es.push_back({b.getStringAttr(name),false,u(width)});
    return BundleType::get(ctx,{{b.getStringAttr("ready"),true,u(1)},
      {b.getStringAttr("valid"),false,u(1)},{b.getStringAttr("bits"),false,BundleType::get(ctx,es)}});
  };
  auto address=token({{"id",4},{"qos",4},{"prot",3},{"cache",4},{"lock",1},
    {"burst",2},{"size",3},{"len",8},{"addr",hostBits}});
  auto master=BundleType::get(ctx,{{b.getStringAttr("aw"),false,address},
    {b.getStringAttr("w"),false,token({{"strb",8},{"last",1},{"data",64}})},
    {b.getStringAttr("b"),true,token({{"id",4},{"resp",2}})},
    {b.getStringAttr("ar"),false,address},
    {b.getStringAttr("r"),true,token({{"id",4},{"last",1},{"data",64},{"resp",2}})}});
  auto port=[](FModuleOp m,StringRef name,Type type,Direction direction)->std::optional<unsigned> {
    for(auto [i,p]:llvm::enumerate(m.getPorts()))
      if(p.name==name&&p.type==type&&p.direction==direction)return i;
    return std::nullopt;
  };
  auto mem=port(inner,"fased_host_mem",master,Direction::Out);
  auto clock=port(inner,"hostClock",ClockType::get(ctx),Direction::In);
  auto reset=port(inner,"hostReset",u(1),Direction::In);
  auto om=port(owner,"fased_host_mem",master,Direction::Out);
  auto oc=port(owner,"hostClock",ClockType::get(ctx),Direction::In);
  auto ore=port(owner,"hostReset",u(1),Direction::In);
  if(!mem||!clock||!reset||!om||!oc||!ore||buffer.getNumPorts()!=4||
      port(buffer,"clock",ClockType::get(ctx),Direction::In)!=std::optional<unsigned>(0)||
      port(buffer,"reset",u(1),Direction::In)!=std::optional<unsigned>(1)||
      port(buffer,"in",master,Direction::In)!=std::optional<unsigned>(2)||
      port(buffer,"out",master,Direction::Out)!=std::optional<unsigned>(3))
    return reject("host crossbar attachment requires exact translated memory, buffer and host-clock ports");
  struct Leaf {const char *name;unsigned width;Direction direction;};
  const Leaf leaves[]{
    {"aw_ready",1,Direction::In},{"aw_valid",1,Direction::Out},
    {"aw_bits_addr",hostBits,Direction::Out},{"aw_bits_len",8,Direction::Out},
    {"w_ready",1,Direction::In},{"w_valid",1,Direction::Out},
    {"w_bits_data",64,Direction::Out},{"w_bits_last",1,Direction::Out},
    {"b_ready",1,Direction::Out},{"b_valid",1,Direction::In},
    {"ar_ready",1,Direction::In},{"ar_valid",1,Direction::Out},
    {"ar_bits_addr",hostBits,Direction::Out},{"r_ready",1,Direction::Out},
    {"r_valid",1,Direction::In},{"r_bits_data",64,Direction::In}};
  std::map<std::string,unsigned> old,copied;
  std::set<std::string> consumed{"fased_host_mem"};
  for(auto [i,p]:llvm::enumerate(inner.getPorts()))old[p.name.getValue().str()]=i;
  for(auto leaf:leaves) {
    std::string name="loadmem_mem_"+std::string(leaf.name);
    if(!port(inner,name,u(leaf.width),leaf.direction))
      return reject("host crossbar attachment requires every exact scalar LoadMem memory pin");
    consumed.insert(name);
  }
  for(auto p:inner.getPorts())if(p.name.getValue().starts_with("mem_")||
      (p.name.getValue().starts_with("loadmem_mem_")&&!consumed.count(p.name.getValue().str())))
    return reject("host crossbar attachment found an unexpected public memory pin");
  auto direct=[](FModuleOp m,Value dest,Value source) {
    unsigned matches=0,drivers=0;
    for(auto &op:m.getBodyBlock()->getOperations())if(isa<ConnectOp,StrictConnectOp>(op)) {
      drivers+=op.getOperand(0)==dest;
      matches+=op.getOperand(0)==dest&&op.getOperand(1)==source;
    }
    return drivers==1&&matches==1&&dest.hasOneUse();
  };
  InstanceOp buf;unsigned ownerInstances=0;
  for(auto i:owner.getOps<InstanceOp>()) {
    ++ownerInstances;if(i.getName()=="memory_buffer"&&i.getModuleName()==buffer.getName())buf=i;
  }
  if(ownerInstances!=4||!buf||buf.getNumResults()!=4||
      !direct(owner,owner.getArgument(*om),buf.getResult(3))||
      !buf.getResult(3).hasOneUse()||
      !direct(owner,buf.getResult(0),owner.getArgument(*oc))||
      !direct(owner,buf.getResult(1),owner.getArgument(*ore)))
    return reject("host crossbar attachment requires the unique directly buffered translated master");
  bool used=false;circuit.walk([&](InstanceOp i){used|=i.getModuleName()==oldName;});
  if(used)return reject("host crossbar attachment requires an uninstantiated active boundary");
  if(print) {
    InstanceOp sim,load;unsigned instances=0;
    for(auto i:inner.getOps<InstanceOp>()) {
      ++instances;
      if(i.getName()=="sim"&&i.getModuleName()==owner.getName())sim=i;
      if(loadEngine&&i.getName()=="loadmem"&&i.getModuleName()==loadEngine.getName())load=i;
    }
    if(instances!=2||!sim||!load||loadEngine.getNumPorts()!=19||
        sim.getNumResults()!=owner.getNumPorts()||load.getNumResults()!=19||
        port(loadEngine,"clock",ClockType::get(ctx),Direction::In)!=std::optional<unsigned>(0)||
        port(loadEngine,"reset",u(1),Direction::In)!=std::optional<unsigned>(1)||
        !direct(inner,inner.getArgument(*mem),sim.getResult(*om))||
        !direct(inner,sim.getResult(*oc),inner.getArgument(*clock))||
        !direct(inner,sim.getResult(*ore),inner.getArgument(*reset))||
        !direct(inner,load.getResult(0),inner.getArgument(*clock))||
        !direct(inner,load.getResult(1),inner.getArgument(*reset)))
      return reject("host crossbar attachment requires direct Print memory/clock/reset forwarding");
    auto mcr=port(owner,"loadmem_mcr",loadEngine.getPortType(2),Direction::In);
    if(!mcr||loadEngine.getPortName(2)!="mcr"||loadEngine.getPortDirection(2)!=Direction::Out||
        !direct(inner,sim.getResult(*mcr),load.getResult(2)))
      return reject("host crossbar attachment requires the direct Print LoadMem MCR binding");
    for(auto [i,p]:llvm::enumerate(loadEngine.getPorts()))if(i>=3) {
      auto index=port(inner,p.name.getValue(),p.type,p.direction);
      if(!index||!consumed.count(p.name.getValue().str())||
          !direct(inner,p.direction==Direction::In?load.getResult(i):inner.getArgument(*index),
            p.direction==Direction::In?inner.getArgument(*index):load.getResult(i)))
        return reject("host crossbar attachment requires every direct Print LoadMem memory connection");
    }
  }
  // All fallible validation precedes mutation, including component name checks.
  if(failed(buildHostMemoryCrossbar(circuit,options,error)))return failure();
  FModuleOp xbar;for(auto m:circuit.getOps<FModuleOp>())if(m.getName()=="GGHostMemoryCrossbar")xbar=m;
  SmallVector<PortInfo> ports;
  for(auto p:inner.getPorts())if(!consumed.count(p.name.getValue().str())) {
    copied[p.name.getValue().str()]=ports.size();ports.push_back(p);
  }
  unsigned memStart=ports.size();auto physical=cast<FVectorType>(xbar.getPortType(4)).getElementType();
  for(unsigned i=0;i<options.channels;++i)
    ports.push_back({b.getStringAttr("mem_"+std::to_string(i)),physical,Direction::Out});
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper=b.create<FModuleOp>(loc,b.getStringAttr(newName),inner.getConventionAttr(),ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim=b.create<InstanceOp>(loc,inner,"sim"),cross=b.create<InstanceOp>(loc,xbar,"memory_crossbar");
  auto connect=[&](Value d,Value s){b.create<StrictConnectOp>(loc,d,s);};
  auto f=[&](Value v,StringRef n)->Value{return b.create<SubfieldOp>(loc,v,n);};
  auto k=[&](unsigned w,unsigned n)->Value{return b.create<ConstantOp>(loc,u(w),APInt(w,n));};
  for(auto [name,i]:copied) {
    bool in=inner.getPortDirection(old.at(name))==Direction::In;
    b.create<ConnectOp>(loc,in?sim.getResult(old.at(name)):wrapper.getArgument(i),
      in?wrapper.getArgument(i):sim.getResult(old.at(name)));
  }
  connect(cross.getResult(0),wrapper.getArgument(copied.at("hostClock")));
  connect(cross.getResult(1),wrapper.getArgument(copied.at("hostReset")));
  // Field order differs between the standalone crossbar and the retained
  // FASED bundle. Connect by field name, respecting every nested flip.
  std::function<void(Value,Value,bool)> join=[&](Value dest,Value source,bool reverse) {
    if(auto bundle=dyn_cast<BundleType>(dest.getType())) {
      for(auto e:bundle.getElements())join(f(dest,e.name),f(source,e.name),reverse!=e.isFlip);
    } else connect(reverse?source:dest,reverse?dest:source);
  };
  join(cross.getResult(3),sim.getResult(*mem),false);
  std::set<std::string> bound;
  for(auto leaf:leaves) {
    StringRef name=leaf.name;auto split=name.find('_');auto ch=name.take_front(split);name=name.drop_front(split+1);
    Value value=f(cross.getResult(2),ch);
    if(name.consume_front("bits_"))value=f(f(value,"bits"),name);else value=f(value,name);
    Value scalar=sim.getResult(old.at("loadmem_mem_"+std::string(leaf.name)));
    connect(leaf.direction==Direction::In?scalar:value,leaf.direction==Direction::In?value:scalar);
    bound.insert(leaf.name);
  }
  for(StringRef ch:{"aw","w","ar"}) {
    Value payload=f(f(cross.getResult(2),ch),"bits");
    for(auto e:cast<BundleType>(payload.getType()).getElements())
      if(!bound.count(ch.str()+"_bits_"+e.name.getValue().str())) {
        unsigned width=*cast<UIntType>(e.type).getWidth();
        unsigned value=e.name=="size"?3:e.name=="burst"?1:e.name=="strb"?255:0;
        connect(f(payload,e.name),k(width,value));
      }
  }
  for(unsigned i=0;i<options.channels;++i)
    b.create<ConnectOp>(loc,wrapper.getArgument(memStart+i),b.create<SubindexOp>(loc,cross.getResult(4),i));
  // Consumed memory targets stay on the retained inner module. Only copied
  // public targets move; every circuit prefix follows the new active top.
  std::string oldPrefix="~"+oldName.str(),newPrefix="~"+newName.str(),modulePrefix="|"+oldName.str()+">";
  std::function<Attribute(Attribute)> retarget=[&](Attribute a)->Attribute {
    if(auto s=dyn_cast<StringAttr>(a)) {
      auto value=s.getValue();if(value==oldPrefix)return b.getStringAttr(newPrefix);
      if(!value.consume_front(oldPrefix+"|"))return a;
      std::string suffix="|"+value.str();StringRef ref(suffix);
      if(ref.consume_front(modulePrefix)&&copied.count(ref.take_front(ref.find_first_of(".[")).str()))
        suffix.replace(0,modulePrefix.size(),"|"+newName.str()+">");
      return b.getStringAttr(newPrefix+suffix);
    }
    if(auto xs=dyn_cast<ArrayAttr>(a)){SmallVector<Attribute> out;for(auto x:xs)out.push_back(retarget(x));return b.getArrayAttr(out);}
    if(auto xs=dyn_cast<DictionaryAttr>(a)){NamedAttrList out;for(auto x:xs)out.set(x.getName(),retarget(x.getValue()));return out.getDictionary(ctx);}
    return a;
  };
  circuit->setAttr("rawAnnotations",retarget(raw));circuit.setNameAttr(b.getStringAttr(newName));return success();
}

LogicalResult goldengate::attachFASEDHostMemoryCrossbar(CircuitOp circuit,
    std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  unsigned count,hostBits;
  HostMemoryPlatformGeometry physical;
  HostMemoryAllocation allocation;
  if(failed(getFASEDModelCount(circuit,count,error))||
     failed(getHostMemoryAddressBits(circuit,hostBits,error))||
     failed(getHostMemoryPlatformGeometry(circuit,physical,error))||
     failed(getHostMemoryAllocation(circuit,hostBits,allocation,error)))return failure();
  if(circuit.getName()!="GGFASEDAddressTranslationWrapper"||allocation.constructors.size()!=count)
    return reject("FASED crossbar requires the complete buffered translation boundary");
  auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if(!raw)return reject("FASED crossbar requires retained annotations");
  for(auto m:circuit.getOps<FModuleLike>())
    if(m.getModuleName()=="GGHostMemoryCrossbarWrapper"||m.getModuleName()=="GGHostMemoryCrossbar"||m.getModuleName().starts_with("GGHostXbar"))
      return reject("FASED crossbar module names already exist");
  auto find=[&](StringRef name){FModuleOp result;for(auto m:circuit.getOps<FModuleOp>())if(m.getName()==name)result=m;return result;};
  FModuleOp inner=find(circuit.getName());
  if(!inner)return reject("FASED crossbar needs a concrete active boundary");
  auto port=[](FModuleOp m,StringRef name,Type type,Direction direction)->std::optional<unsigned> {
    for(auto [i,p]:llvm::enumerate(m.getPorts()))if(p.name==name&&p.type==type&&p.direction==direction)return i;
    return std::nullopt;
  };
  auto direct=[](FModuleOp m,Value dest,Value source) {
    unsigned drivers=0,matches=0;
    for(auto &op:*m.getBodyBlock())if(isa<ConnectOp,StrictConnectOp>(op)) {
      drivers+=op.getOperand(0)==dest;matches+=op.getOperand(0)==dest&&op.getOperand(1)==source;
    }
    return drivers==1&&matches==1&&dest.hasOneUse();
  };
  auto *ctx=circuit.getContext();OpBuilder b(ctx);auto loc=circuit.getLoc();
  auto u=[&](unsigned n){return UIntType::get(ctx,n,false);};
  auto clockType=ClockType::get(ctx);
  auto clock=port(inner,"hostClock",clockType,Direction::In),reset=port(inner,"hostReset",u(1),Direction::In);
  if(!clock||!reset)return reject("FASED crossbar requires host clock/reset");
  SmallVector<unsigned> memoryPorts(count),orderedModels;
  std::set<std::string> consumed;
  HostMemoryCrossbarOptions options;
  options.channels=physical.connectedChannels;options.channelAddressBits=physical.addressBits;options.channelIDBits=physical.idBits;
  if(failed(getHostMemoryIDSpaceConstraint(circuit,options.idSpace,error)))return failure();
  for(auto &region:allocation.regions)for(unsigned index:region.constructors)orderedModels.push_back(index);
  if(orderedModels.size()!=count)return reject("FASED crossbar lacks the complete region connection order");
  for(unsigned index=0;index<count;++index) {
    FASEDModelStage stage(index,count,false,true,"","FASEDAddressTranslationWrapper");
    auto g=stage.geometry(circuit);auto master=getFASEDHostMasterType(ctx,hostBits,g.idBits);
    auto name=stage.name("fased_host_mem"),ownerName=stage.modelWrapper("FASEDAddressTranslationWrapper");
    auto memory=port(inner,name,master,Direction::Out);
    if(!validFASEDGeometry(g)||!memory||failed(checkFASEDHostOwner(circuit,ownerName,error)))
      return reject("FASED crossbar requires every constructor-sized master and unique sim path");
    memoryPorts[index]=*memory;consumed.insert(name);
    auto current=inner;
    while(current.getName()!=ownerName) {
      InstanceOp sim;for(auto i:current.getOps<InstanceOp>())if(i.getName()=="sim")sim=i;
      auto child=sim?find(sim.getModuleName()):FModuleOp{};
      if(!child||sim.getNumResults()!=child.getNumPorts())return reject("FASED crossbar has an invalid source hierarchy");
      auto cm=port(current,name,master,Direction::Out),cc=port(current,"hostClock",clockType,Direction::In),cr=port(current,"hostReset",u(1),Direction::In);
      auto sm=port(child,name,master,Direction::Out),sc=port(child,"hostClock",clockType,Direction::In),sr=port(child,"hostReset",u(1),Direction::In);
      if(!cm||!cc||!cr||!sm||!sc||!sr||
         !direct(current,current.getArgument(*cm),sim.getResult(*sm))||
         !direct(current,sim.getResult(*sc),current.getArgument(*cc))||
         !direct(current,sim.getResult(*sr),current.getArgument(*cr)))
        return reject("FASED crossbar requires direct master and host-clock forwarding on every sim hop");
      current=child;
    }
    auto om=port(current,name,master,Direction::Out),oc=port(current,"hostClock",clockType,Direction::In),orr=port(current,"hostReset",u(1),Direction::In);
    auto buffer=find(stage.name("GGFASEDHostMemoryBuffer"));InstanceOp instance;unsigned instances=0;
    for(auto i:current.getOps<InstanceOp>()) {++instances;if(i.getName()=="memory_buffer"&&i.getModuleName()==stage.name("GGFASEDHostMemoryBuffer"))instance=i;}
    if(!om||!oc||!orr||!buffer||buffer.getNumPorts()!=4||instances!=4||!instance||instance.getNumResults()!=4||
       port(buffer,"clock",clockType,Direction::In)!=std::optional<unsigned>(0)||
       port(buffer,"reset",u(1),Direction::In)!=std::optional<unsigned>(1)||
       port(buffer,"in",master,Direction::In)!=std::optional<unsigned>(2)||
       port(buffer,"out",master,Direction::Out)!=std::optional<unsigned>(3)||
       !direct(current,current.getArgument(*om),instance.getResult(3))||
       !direct(current,instance.getResult(0),current.getArgument(*oc))||
       !direct(current,instance.getResult(1),current.getArgument(*orr)))
      return reject("FASED crossbar requires every directly buffered source and host-clock binding");
  }
  for(unsigned index:orderedModels) {
    FASEDModelStage stage(index,count,false,true,"","FASEDAddressTranslationWrapper");auto g=stage.geometry(circuit);
    options.targets.push_back({g.idBits,g.idReuse});
  }
  struct Leaf {const char *name;unsigned width;Direction direction;};
  const Leaf leaves[]{
    {"aw_ready",1,Direction::In},{"aw_valid",1,Direction::Out},{"aw_bits_addr",hostBits,Direction::Out},{"aw_bits_len",8,Direction::Out},
    {"w_ready",1,Direction::In},{"w_valid",1,Direction::Out},{"w_bits_data",64,Direction::Out},{"w_bits_last",1,Direction::Out},
    {"b_ready",1,Direction::Out},{"b_valid",1,Direction::In},{"ar_ready",1,Direction::In},{"ar_valid",1,Direction::Out},
    {"ar_bits_addr",hostBits,Direction::Out},{"r_ready",1,Direction::Out},{"r_valid",1,Direction::In},{"r_bits_data",64,Direction::In}};
  std::map<std::string,unsigned> old,copied;
  for(auto [i,p]:llvm::enumerate(inner.getPorts()))if(!old.emplace(p.name.getValue().str(),i).second)return reject("FASED crossbar source has duplicate ports");
  for(auto leaf:leaves) {
    std::string name="loadmem_mem_"+std::string(leaf.name);
    if(!port(inner,name,u(leaf.width),leaf.direction))return reject("FASED crossbar requires all scalar LoadMem memory pins");
    consumed.insert(name);
  }
  for(auto p:inner.getPorts())if(p.name.getValue().starts_with("mem_")||
      (p.name.getValue().starts_with("loadmem_mem_")&&!consumed.count(p.name.getValue().str())))
    return reject("FASED crossbar source has unexpected memory pins");
  // Component validation is atomic, including physical-ID capacity. All source
  // contracts have passed before publishing any helper or changing annotations.
  if(failed(buildHostMemoryCrossbar(circuit,options,error)))return failure();
  auto xbar=find("GGHostMemoryCrossbar");unsigned memPort=count+3;
  SmallVector<PortInfo> ports;for(auto p:inner.getPorts())if(!consumed.count(p.name.getValue().str())) {
    copied[p.name.getValue().str()]=ports.size();ports.push_back(p);
  }
  unsigned firstMem=ports.size();auto channel=cast<FVectorType>(xbar.getPortType(memPort)).getElementType();
  for(unsigned i=0;i<options.channels;++i)ports.push_back({b.getStringAttr("mem_"+std::to_string(i)),channel,Direction::Out});
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper=b.create<FModuleOp>(loc,b.getStringAttr("GGHostMemoryCrossbarWrapper"),inner.getConventionAttr(),ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim=b.create<InstanceOp>(loc,inner,"sim"),cross=b.create<InstanceOp>(loc,xbar,"memory_crossbar");
  auto connect=[&](Value d,Value s){b.create<StrictConnectOp>(loc,d,s);};
  auto f=[&](Value v,StringRef n)->Value{return b.create<SubfieldOp>(loc,v,n);};
  for(auto [name,i]:copied) {
    bool in=inner.getPortDirection(old.at(name))==Direction::In;
    b.create<ConnectOp>(loc,in?sim.getResult(old.at(name)):wrapper.getArgument(i),in?wrapper.getArgument(i):sim.getResult(old.at(name)));
  }
  connect(cross.getResult(0),wrapper.getArgument(copied.at("hostClock")));connect(cross.getResult(1),wrapper.getArgument(copied.at("hostReset")));
  std::function<void(Value,Value,bool)> join=[&](Value dest,Value source,bool reverse) {
    if(auto bundle=dyn_cast<BundleType>(dest.getType()))for(auto e:bundle.getElements())join(f(dest,e.name),f(source,e.name),reverse!=e.isFlip);
    else connect(reverse?source:dest,reverse?dest:source);
  };
  for(auto [input,index]:llvm::enumerate(orderedModels))join(cross.getResult(3+input),sim.getResult(memoryPorts[index]),false);
  std::set<std::string> bound;
  for(auto leaf:leaves) {
    StringRef name=leaf.name;auto split=name.find('_');auto ch=name.take_front(split);name=name.drop_front(split+1);
    Value value=f(cross.getResult(2),ch);if(name.consume_front("bits_"))value=f(f(value,"bits"),name);else value=f(value,name);
    Value scalar=sim.getResult(old.at("loadmem_mem_"+std::string(leaf.name)));
    connect(leaf.direction==Direction::In?scalar:value,leaf.direction==Direction::In?value:scalar);bound.insert(leaf.name);
  }
  for(StringRef ch:{"aw","w","ar"}) {
    Value payload=f(f(cross.getResult(2),ch),"bits");
    for(auto e:cast<BundleType>(payload.getType()).getElements())if(!bound.count(ch.str()+"_bits_"+e.name.getValue().str())) {
      unsigned width=*cast<UIntType>(e.type).getWidth(),value=e.name=="size"?3:e.name=="burst"?1:e.name=="strb"?255:0;
      connect(f(payload,e.name),b.create<ConstantOp>(loc,u(width),APInt(width,value)));
    }
  }
  for(unsigned i=0;i<options.channels;++i)b.create<ConnectOp>(loc,wrapper.getArgument(firstMem+i),b.create<SubindexOp>(loc,cross.getResult(memPort),i));
  // Keep consumed targets on the retained source module. Copied public targets
  // transfer to the new wrapper; every circuit prefix follows the active top.
  std::string oldPrefix="~"+circuit.getName().str(),newPrefix="~GGHostMemoryCrossbarWrapper",modulePrefix="|"+circuit.getName().str()+">";
  std::function<Attribute(Attribute)> retarget=[&](Attribute a)->Attribute {
    if(auto s=dyn_cast<StringAttr>(a)) {
      auto value=s.getValue();if(value==oldPrefix)return b.getStringAttr(newPrefix);
      if(!value.consume_front(oldPrefix+"|"))return a;
      std::string suffix="|"+value.str();StringRef ref(suffix);
      if(ref.consume_front(modulePrefix)&&copied.count(ref.take_front(ref.find_first_of(".[")).str()))suffix.replace(0,modulePrefix.size(),"|GGHostMemoryCrossbarWrapper>");
      return b.getStringAttr(newPrefix+suffix);
    }
    if(auto xs=dyn_cast<ArrayAttr>(a)){SmallVector<Attribute> result;for(auto x:xs)result.push_back(retarget(x));return b.getArrayAttr(result);}
    if(auto xs=dyn_cast<DictionaryAttr>(a)){NamedAttrList result;for(auto x:xs)result.set(x.getName(),retarget(x.getValue()));return result.getDictionary(ctx);}
    return a;
  };
  circuit->setAttr("rawAnnotations",retarget(raw));circuit.setNameAttr(b.getStringAttr("GGHostMemoryCrossbarWrapper"));return success();
}

LogicalResult goldengate::validateFASEDHostMemoryCrossbar(CircuitOp circuit,
    std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(!circuit||circuit.getName()!="GGHostMemoryCrossbarWrapper")
    return reject("FASED crossbar validation needs its actual active boundary");
  const StringRef predecessor="GGFASEDAddressTranslationWrapper";
  auto generated=[](StringRef name) {
    return name=="GGHostMemoryCrossbarWrapper"||name=="GGHostMemoryCrossbar"||name.starts_with("GGHostXbar");
  };
  std::map<std::string,FModuleOp> actual;
  bool original=false;
  for(auto module:circuit.getOps<FModuleLike>()) {
    auto name=module.getModuleName();original|=name==predecessor;
    if(generated(name)) {
      auto concrete=dyn_cast<FModuleOp>(module.getOperation());
      if(!concrete||!actual.emplace(name.str(),concrete).second)
        return reject("FASED crossbar has ambiguous or external generated definitions");
    }
  }
  if(!original||!actual.count("GGHostMemoryCrossbarWrapper")||!actual.count("GGHostMemoryCrossbar"))
    return reject("FASED crossbar is missing its real predecessor or complete attachment");
  OwningOpRef<CircuitOp> staged(cast<CircuitOp>(circuit->clone()));
  for(auto module:llvm::make_early_inc_range(staged->getOps<FModuleLike>()))
    if(generated(module.getModuleName()))module.erase();
  auto raw=(*staged)->getAttrOfType<ArrayAttr>("rawAnnotations");
  if(!raw)return reject("FASED crossbar validation needs retained source annotations");
  SmallVector<Attribute> restored;
  const std::string old="~GGHostMemoryCrossbarWrapper",next="~"+predecessor.str();
  for(auto attr:raw)restored.push_back(mapRetainedAnnotationTargets(attr,[&](StringAttr target) {
    auto value=target.getValue();
    if(value==old)return StringAttr::get(circuit.getContext(),next);
    if(!value.consume_front(old+"|"))return target;
    if(value.consume_front("GGHostMemoryCrossbarWrapper>"))
      return StringAttr::get(circuit.getContext(),next+"|"+predecessor.str()+">"+value.str());
    return StringAttr::get(circuit.getContext(),next+"|"+value.str());
  }));
  (*staged)->setAttr("rawAnnotations",ArrayAttr::get(circuit.getContext(),restored));staged->setName(predecessor);
  if(failed(attachFASEDHostMemoryCrossbar(*staged,error))||failed(verify(*staged)))return failure();
  unsigned checked=0;
  for(auto module:staged->getOps<FModuleLike>())if(generated(module.getModuleName())) {
    auto found=actual.find(module.getModuleName().str());
    auto expected=dyn_cast<FModuleOp>(module.getOperation());
    if(found==actual.end()||!expected||!haveEquivalentFIRRTLModuleDefinitions(found->second,expected))
      return reject("FASED crossbar differs from its complete regenerated attachment or arbitration/queue hardware");
    ++checked;
  }
  if(checked!=actual.size())return reject("FASED crossbar has unexpected generated helper definitions");
  return success();
}
