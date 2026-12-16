// See LICENSE for license details.
// Oracle: FPGATopImp clock/reset, WidgetMMIO, mem and cpu_managed_axi4 IO.
// Requires: uninstantiated supported CPU platform wrapper, exact U250/F2
// AXI4 port contracts, uniquely forwarded platform ports, retained annotations.
// Annotations consumed: none. Produces HostClockSource on FPGATop.clock.
// Transferred: the five public port targets (hostClock/hostReset renamed).
// Preserved: every other target on the retained inner module, all old bodies.
// Mutation: one FPGATop module/instance and five ordinary aggregate connects.
// Diagnostic outputs remain internal; no input, protocol field, state, clock
// gate or reset rule is removed. No new buffering or target-cycle logic.
// Required analysis: boundary port/driver contract and FAME host identities.
// Preserves existing SSA/operations; hierarchy analyses must be rebuilt.
#include "goldengate/FPGATopShell.h"
#include "goldengate/AnnotationClasses.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/OwningOpRef.h"
#include "goldengate/HostMemoryGeometry.h"
#include "goldengate/PlatformGeometry.h"
#include <functional>
#include <map>
#include <set>
using namespace mlir;
using namespace circt::firrtl;
namespace {
using Contract = std::map<std::string, std::pair<unsigned, bool>>;
// bool is the leaf's input direction after resolving all bundle flips.
bool flatten(Type t, std::string path, bool input, Contract &out,
             bool allowVectors = false) {
  if (auto bundle = dyn_cast<BundleType>(t)) {
    for (auto f : bundle.getElements())
      if (!flatten(f.type, path + "." + f.name.getValue().str(),
                   input != f.isFlip, out, allowVectors)) return false;
    return true;
  }
  // FRFCFS retains vector observations (scheduler entries, rank/bank status,
  // LLC MSHRs and metadata). Resolve every element's leaves just as for a
  // bundle; a vector must not conceal a flipped input or a clock/reset leaf.
  if (auto vector = dyn_cast<FVectorType>(t)) {
    if (!allowVectors) return false;
    for (unsigned i = 0; i < vector.getNumElements(); ++i)
      if (!flatten(vector.getElementType(),
                   path + "[" + std::to_string(i) + "]", input, out, true))
        return false;
    return true;
  }
  auto u = dyn_cast<UIntType>(t);
  return u && u.getWidth() && out.emplace(path, std::make_pair(*u.getWidth(), input)).second;
}
Contract expected(StringRef root, unsigned controlBits, unsigned hostAddrBits, unsigned cpuIDBits, unsigned cpuDataBits, unsigned memoryIDBits) {
  Contract out;
  using Fields = ArrayRef<std::pair<StringRef, unsigned>>;
  bool master = root.starts_with("mem_");
  auto channel = [&](StringRef n, Fields fields) {
    bool request = n == "aw" || n == "w" || n == "ar";
    bool input = request != master;
    auto prefix = root.str() + "." + n.str();
    out[prefix + ".ready"] = {1, !input};
    out[prefix + ".valid"] = {1, input};
    for (auto [f,w] : fields) out[prefix + ".bits." + f.str()] = {w,input};
  };
  if (root == "ctrl") {
    const std::pair<StringRef,unsigned> address[]{{"addr",controlBits},{"len",8},{"size",3},{"burst",2},{"lock",1},{"cache",4},{"prot",3},{"qos",4},{"region",4},{"id",12},{"user",1}};
    channel("aw",address); channel("ar",address);
    channel("w",{{"data",32},{"last",1},{"id",12},{"strb",4},{"user",1}});
    channel("b",{{"resp",2},{"id",12},{"user",1}});
    channel("r",{{"resp",2},{"data",32},{"last",1},{"id",12},{"user",1}});
  } else {
    const std::pair<StringRef,unsigned> address[]{{"id",master?memoryIDBits:cpuIDBits},{"addr",master?hostAddrBits:64u},{"len",8},{"size",3},{"burst",2},{"lock",1},{"cache",4},{"prot",3},{"qos",4}};
    channel("aw",address); channel("ar",address);
    channel("w",{{"data",master?64u:cpuDataBits},{"strb",master?8u:cpuDataBits / 8},{"last",1}});
    channel("b",{{"id",master?memoryIDBits:cpuIDBits},{"resp",2}});
    channel("r",{{"id",master?memoryIDBits:cpuIDBits},{"data",master?64u:cpuDataBits},{"resp",2},{"last",1}});
  }
  return out;
}
} // namespace
namespace {
LogicalResult forwardMemorylessControl(CircuitOp circuit,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  constexpr StringLiteral oldName="GGControlMasterWrapper",newName="GGNoMemoryPlatformWrapper";
  bool memory;
  if(failed(goldengate::getHostMemoryEnabled(circuit,memory,error)))return failure();
  if(memory||circuit.getName()!=oldName)return reject("memoryless forwarding requires the completed control master");
  auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations");FModuleOp inner;
  for(auto m:circuit.getOps<FModuleLike>()) {
    if(m.getModuleName()==newName)return reject("memoryless platform wrapper already exists");
    if(m.getModuleName()==oldName)inner=dyn_cast<FModuleOp>(m.getOperation());
  }
  if(!inner||!raw)return reject("memoryless platform requires its control master and annotations");
  bool used=false;circuit.walk([&](InstanceOp i){used|=i.getModuleName()==oldName;});
  if(used)return reject("memoryless control master must be uninstantiated");
  auto *ctx=circuit.getContext();OpBuilder b(ctx);auto loc=circuit.getLoc();
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper=b.create<FModuleOp>(loc,b.getStringAttr(newName),inner.getConventionAttr(),inner.getPorts());
  b.setInsertionPointToStart(wrapper.getBodyBlock());auto sim=b.create<InstanceOp>(loc,inner,"sim");
  for(auto [i,p]:llvm::enumerate(inner.getPorts())) {
    Value a=wrapper.getArgument(i),v=sim.getResult(i);
    b.create<ConnectOp>(loc,p.direction==Direction::In?v:a,p.direction==Direction::In?a:v);
  }
  std::string oldCircuit="~"+oldName.str(),nextCircuit="~"+newName.str();
  std::string topPort="|"+oldName.str()+">";
  std::function<Attribute(Attribute)> retarget=[&](Attribute a)->Attribute {
    if(auto s=dyn_cast<StringAttr>(a)) {
      auto value=s.getValue();if(value==oldCircuit)return b.getStringAttr(nextCircuit);
      if(!value.consume_front(oldCircuit+"|"))return a;
      std::string suffix="|"+value.str();StringRef reference(suffix);
      if(reference.consume_front(topPort))suffix="|"+newName.str()+">"+reference.str();
      return b.getStringAttr(nextCircuit+suffix);
    }
    if(auto xs=dyn_cast<ArrayAttr>(a)){SmallVector<Attribute> out;for(auto x:xs)out.push_back(retarget(x));return b.getArrayAttr(out);}
    if(auto xs=dyn_cast<DictionaryAttr>(a)){NamedAttrList out;for(auto x:xs)out.set(x.getName(),retarget(x.getValue()));return out.getDictionary(ctx);}
    return a;
  };
  circuit->setAttr("rawAnnotations",retarget(raw));circuit.setNameAttr(b.getStringAttr(newName));return success();
}
}
LogicalResult goldengate::assembleFPGATopShell(CircuitOp circuit,
                                              std::string &error, bool isF2,
                                              unsigned controlAddressBits) {
  if(circuit.getName()=="GGControlMasterWrapper") {
    // Check the complete composition before changing the caller's circuit.
    // The extra stateless boundary forwards the control bundle assembled from
    // scalar dispatcher ports, just as the CPU/memory adapters do otherwise.
    OwningOpRef<CircuitOp> staged(cast<CircuitOp>(circuit->clone()));
    if(failed(forwardMemorylessControl(*staged,error))||
        failed(attachFPGATopShell(*staged,staged->getName(),error,isF2,controlAddressBits)))return failure();
    if(failed(forwardMemorylessControl(circuit,error)))return failure();
  }
  return attachFPGATopShell(circuit, circuit.getName(), error, isF2, controlAddressBits);
}
LogicalResult goldengate::attachFPGATopShell(CircuitOp circuit,
                                           StringRef oldName,
                                           std::string &error, bool isF2,
                                           unsigned controlAddressBits) {
  unsigned controlBits=controlAddressBits?controlAddressBits:(isF2?32u:25u);
  if(controlBits<3||controlBits>63){error="FPGATop control address width must be from3 through63";return failure();}
  HostMemoryPlatformGeometry memoryGeometry;
  if(failed(getHostMemoryPlatformGeometry(circuit,memoryGeometry,error)))return failure();
  unsigned hostAddrBits=memoryGeometry.addressBits;
  unsigned cpuIDBits, cpuDataBits;
  if (failed(getCPUManagedIDBits(circuit, cpuIDBits, error)) ||
      failed(getCPUManagedDataBits(circuit, cpuDataBits, error))) return failure();
  constexpr StringLiteral newName="FPGATop";
  auto reject=[&](StringRef s){error=s.str();return failure();};
  bool memory;
  if(failed(getHostMemoryEnabled(circuit,memory,error)))return failure();
  bool print = oldName == "GGPrintCPUStreamPlatformWrapper";
  bool crossbar = oldName == "GGHostMemoryCrossbarWrapper";
  bool noCPU = !memory ? oldName=="GGNoMemoryPlatformWrapper" : oldName == "GGHostMemoryPlatformWrapper" || crossbar;
  if (!print && !noCPU && oldName != "GGCPUStreamPlatformWrapper")
    return reject("unsupported FPGATop CPU platform boundary");
  FModuleOp inner;
  for (auto m:circuit.getOps<FModuleLike>()) {
    if (m.getModuleName()==newName) return reject("FPGATop shell already exists");
    if (m.getModuleName()==oldName) inner=dyn_cast<FModuleOp>(m.getOperation());
  }
  auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (circuit.getName()!=oldName||!inner||!raw)
    return reject("FPGATop shell requires the assembled CPU/memory/control boundary and annotations");
  std::map<std::string,unsigned> old;
  std::map<std::string,std::string> publicNames{{"hostClock","clock"},{"hostReset","reset"},{"ctrl","ctrl"},{"mem_0","mem_0"},{"cpu_managed_axi4","cpu_managed_axi4"}};
  if (noCPU) publicNames.erase("cpu_managed_axi4");
  if (!memory) publicNames.erase("mem_0");
  for(unsigned i=1;i<memoryGeometry.connectedChannels;++i) {
    auto name="mem_"+std::to_string(i);publicNames[name]=name;
  }
  const std::set<std::string> clocks{"peekPokeBridge_clock","resetBridge_clock","ep_clock","ep_1_clock","ep_2_clock","tracerv_tiletrace_clock","ep_3_clock"};
  // PrintSynthesis exports aliases of target domain clocks after bridge
  // extraction. They remain private observations in the complete platform.
  // Admit an extra Clock only if its unique forwarding path reaches an exact
  // retained channel-domain port; a spelling/prefix alone is not a contract.
  std::set<std::pair<Operation *, unsigned>> channelClocks;
  std::set<std::string> channelClockTargets;
  for (auto attr : raw) {
    auto row = dyn_cast<DictionaryAttr>(attr);
    if (!row || row.getAs<StringAttr>("class") != AnnotationClasses::ChannelConnection) continue;
    auto clock = row.getAs<StringAttr>("clock");
    if (!clock) continue;
    channelClockTargets.insert(clock.getValue().str());
  }
  // Match the same exact identities without rebuilding every module's full
  // PortInfo list for every channel. Repeated clock annotations have no effect
  // on the set of matched ports.
  for (auto module : circuit.getOps<FModuleOp>()) {
    auto prefix = "~" + circuit.getName().str() + "|" + module.getName().str() + ">";
    for (unsigned index = 0; index < module.getNumPorts(); ++index)
      if (isa<ClockType>(module.getPortType(index)) &&
          channelClockTargets.count(prefix + module.getPortName(index).str()))
        channelClocks.emplace(module.getOperation(), index);
  }
  auto channelClockAlias = [&](unsigned index) {
    std::set<std::pair<Operation *, unsigned>> visited;
    FModuleOp module = inner;
    while (module && visited.emplace(module.getOperation(), index).second) {
      if (channelClocks.count({module.getOperation(), index})) return true;
      Value source; unsigned drivers = 0;
      for (auto &op : *module.getBodyBlock())
        if (isa<ConnectOp, StrictConnectOp>(op) && op.getOperand(0) == module.getArgument(index)) {
          ++drivers; source = op.getOperand(1);
        }
      if (drivers != 1) return false;
      auto result = dyn_cast<OpResult>(source);
      auto instance = result ? dyn_cast<InstanceOp>(result.getOwner()) : InstanceOp{};
      if (!instance || instance.getPortDirection(result.getResultNumber()) != Direction::Out)
        return false;
      index = result.getResultNumber();
      FModuleOp child;
      for (auto candidate : circuit.getOps<FModuleOp>())
        if (candidate.getName() == instance.getModuleName()) child = candidate;
      module = child;
    }
    return false;
  };

  for (auto [i,p]:llvm::enumerate(inner.getPorts())) {
    auto n=p.name.getValue(); if (!old.emplace(n.str(),i).second) return reject("duplicate platform port name");
    if (publicNames.count(n.str())) {
      if (n=="hostClock") {
        if (!isa<ClockType>(p.type)||p.direction!=Direction::In) return reject("invalid host clock port");
      } else if (n=="hostReset") {
        auto u=dyn_cast<UIntType>(p.type);
        if (!u||u.getWidth()!=1||p.direction!=Direction::In) return reject("invalid host reset port");
      } else {
        Contract actual;
        if (!isa<BundleType>(p.type)||!flatten(p.type,n.str(),p.direction==Direction::In,actual)||actual!=expected(n, controlBits, hostAddrBits, cpuIDBits, cpuDataBits, memoryGeometry.idBits))
          return reject("platform AXI4 fields have unsupported widths, directions or field names");
      }
    } else {
      if (p.direction!=Direction::Out) return reject("FPGATop shell would hide an input port");
      if (clocks.count(n.str()) || (isa<ClockType>(p.type) && channelClockAlias(i))) {
        if (!isa<ClockType>(p.type)) return reject("invalid retained bridge clock");
      } else {
        Contract diagnostic;
        // The validated expanded Print boundary also retains payload probes.
        // Only passive data outputs may be hidden, never protocol inputs or
        // additional clocks. The original boundary keeps its recorded names.
        if ((!print && !(n.starts_with("ctrl_")||n.starts_with("blockdev_")||n.starts_with("fased_")))||
            !flatten(p.type,n.str(),false,diagnostic,true)) return reject(("unrecognized diagnostic output: " + n).str());
        for (auto [name,contract]:diagnostic) if (contract.second) return reject("diagnostic contains an input leaf: " + name);
      }
    }
  }
  for (auto [n,name]:publicNames) if (!old.count(n)) return reject("missing platform shell port");
  bool used=false; circuit.walk([&](InstanceOp i){used|=i.getModuleName()==oldName;});
  InstanceOp sim,cpu; unsigned instances=0;
  for (auto i:inner.getOps<InstanceOp>()) {
    ++instances;
    if(!memory&&i.getName()=="sim")sim=i;
    if (i.getName()=="sim"&&(crossbar ?
        (i.getModuleName()=="GGFASEDAddressTranslationWrapper"||i.getModuleName()=="GGPrintLoadMemWrapper") :
        i.getModuleName()==
        (noCPU ? "GGHostMemoryReadResponseWrapper" :
         print ? "GGPrintCPUStreamWriteResponseBufferWrapper" : "GGHostMemoryPlatformWrapper")||
        (!noCPU&&!print&&i.getModuleName()=="GGHostMemoryCrossbarWrapper"))) sim=i;
    if ((!noCPU && i.getName()=="cpu_port"&&i.getModuleName()=="GGCPUStreamPortAdapter") ||
        (noCPU && !crossbar && i.getName()=="memory_port"&&i.getModuleName()=="GGHostMemoryPortAdapter")||
        (crossbar&&i.getName()=="memory_crossbar"&&i.getModuleName()=="GGHostMemoryCrossbar")) cpu=i;
  }
  if (used||instances!=(!memory&&noCPU?1u:2u)||!sim||(!cpu&&!(noCPU&&!memory))) return reject("FPGATop shell requires the unique CPU platform wrapper");
  if(crossbar) {
    FModuleOp crossbarModule;
    for(auto m:circuit.getOps<FModuleOp>())if(m.getName()==cpu.getModuleName())crossbarModule=m;
    auto ranges=crossbarModule?crossbarModule->getAttrOfType<ArrayAttr>("goldengate.hostMemoryInputIDRanges"):ArrayAttr();
    unsigned inputCount=ranges?ranges.size():2;
    unsigned memoryPort=inputCount+2;
    if(inputCount<2||cpu.getNumResults()!=memoryPort+1||cpu.getPortName(0)!="clock"||cpu.getPortName(1)!="reset"||
        cpu.getPortName(2)!="loadmem"||cpu.getPortName(memoryPort)!="mem"||
        cpu.getPortDirection(0)!=Direction::In||cpu.getPortDirection(1)!=Direction::In||
        cpu.getPortDirection(2)!=Direction::In||cpu.getPortDirection(memoryPort)!=Direction::Out||
        !isa<ClockType>(cpu.getResult(0).getType())||cpu.getResult(1).getType()!=UIntType::get(circuit.getContext(),1))
      return reject("crossbar shell requires the complete host-clocked source/vector interface");
    for(unsigned input=1;input<inputCount;++input)
      if(cpu.getPortName(2+input)!=(ranges?"target_"+std::to_string(input-1):std::string("target"))||cpu.getPortDirection(2+input)!=Direction::In)
        return reject("crossbar shell has an unexpected source port");
    auto vector=dyn_cast<FVectorType>(cpu.getResult(memoryPort).getType());
    if(!vector||vector.getNumElements()!=memoryGeometry.connectedChannels||
        vector.getElementType()!=inner.getPortType(old.at("mem_0")))
      return reject("crossbar shell requires the negotiated physical memory vector");
  }
  for (auto [n,name]:publicNames) {
    auto instance=(n=="cpu_managed_axi4" || (noCPU && StringRef(n).starts_with("mem_")))?cpu:sim; Value v;
    if(crossbar&&StringRef(n).starts_with("mem_")) {
      unsigned index;StringRef(n).drop_front(4).getAsInteger(10,index);
      unsigned memoryPort=cpu.getNumResults()-1;
      auto vector=dyn_cast<FVectorType>(cpu.getResult(memoryPort).getType());
      if(!vector||vector.getNumElements()!=memoryGeometry.connectedChannels)
        return reject("crossbar shell requires its negotiated channel vector");
      for(auto conn:inner.getOps<ConnectOp>())if(conn.getDest()==inner.getArgument(old.at(n)))
        if(auto element=conn.getSrc().getDefiningOp<SubindexOp>();element&&element.getInput()==cpu.getResult(memoryPort)&&element.getIndex()==index)v=conn.getSrc();
    } else for (auto [i,p]:llvm::enumerate(instance.getPortNames()))
      if (cast<StringAttr>(p).getValue()==(noCPU && !crossbar && n=="mem_0" ? "out" : n)) v=instance.getResult(i);
    auto p = inner.getPortDirection(old.at(n)); Value a=inner.getBodyBlock()->getArgument(old.at(n));
    bool crossbarClock=crossbar&&(n=="hostClock"||n=="hostReset");
    if (!v||v.getType()!=a.getType()||(!crossbarClock&&!a.hasOneUse())||!v.hasOneUse())
      return reject("platform port requires one exact child forwarding use");
    Value dest=p==Direction::In?v:a,src=p==Direction::In?a:v;
    unsigned count=0; bool wrong=false;
    // Inspect every driver, including strict connects, so a second driver
    // cannot be concealed by the public argument's single forwarding use.
    inner.walk([&](Operation *op) {
      Value d,s;
      if (auto c=dyn_cast<ConnectOp>(op)) {d=c.getDest();s=c.getSrc();}
      else if (auto c=dyn_cast<StrictConnectOp>(op)) {d=c.getDest();s=c.getSrc();}
      if (d==dest) {++count;wrong|=s!=src;}
    });
    if (count!=1||wrong) return reject("platform port requires a unique direct child connection");
    if(crossbarClock) {
      auto input=cpu.getResult(n=="hostClock"?0:1);unsigned matches=0;
      for(auto conn:inner.getOps<StrictConnectOp>())matches+=conn.getDest()==input&&conn.getSrc()==a;
      if(matches!=1||!input.hasOneUse()||std::distance(a.use_begin(),a.use_end())!=2)
        return reject("crossbar shell requires direct host clock/reset binding to both children");
    }
  }
  unsigned hostClock=0,hostReset=0;
  for (auto a:raw) {
    auto d=dyn_cast<DictionaryAttr>(a); auto cls=d?d.getAs<StringAttr>("class"):StringAttr();
    if (!cls) return reject("malformed platform annotation");
    if (cls.getValue()==AnnotationClasses::HostClockSource) return reject("platform host clock source already exists");
    if (cls.getValue()==AnnotationClasses::HostClock||cls.getValue()==AnnotationClasses::HostReset) {
      bool clock=cls.getValue()==AnnotationClasses::HostClock;
      auto t=d.getAs<StringAttr>("target");
      if (!t||t.getValue()!="~"+oldName.str()+"|"+oldName.str()+">"+(clock?"hostClock":"hostReset"))
        return reject("FAME host clock/reset must identify the active platform inputs");
      (clock?hostClock:hostReset)++;
    }
  }
  if (hostClock!=1||hostReset!=1) return reject("platform shell requires one FAME host clock and reset identity");
  // All rejections precede mutation. The retained diagnostics have no new
  // consumers; normal CIRCT lowering can remove unused logic later.
  auto *ctx=circuit.getContext(); OpBuilder b(ctx); auto loc=circuit.getLoc();
  SmallVector<PortInfo> ports;
  const auto innerPorts = inner.getPorts();
  SmallVector<StringRef> inputNames{"hostClock","hostReset","ctrl"};
  if(memory)inputNames.push_back("mem_0");
  SmallVector<std::string> memoryNames;
  for(unsigned i=1;i<memoryGeometry.connectedChannels;++i)memoryNames.push_back("mem_"+std::to_string(i));
  for(auto &name:memoryNames)inputNames.push_back(name);
  if (!noCPU) inputNames.push_back("cpu_managed_axi4");
  for (auto n:inputNames) {
    auto p=innerPorts[old.at(n.str())]; p.name=b.getStringAttr(publicNames.at(n.str())); ports.push_back(p);
  }
  // FPGATop exposes every physical node, including AXI4TieOff nodes outside
  // the allocated span. Request payloads are DontCare; valid and response
  // ready are false, matching midas/widgets/AXI4TieOff.scala.
  for(unsigned i=memoryGeometry.connectedChannels;memory&&i<memoryGeometry.channels;++i) {
    auto p=innerPorts[old.at("mem_0")];p.name=b.getStringAttr("mem_"+std::to_string(i));ports.push_back(p);
  }
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper=b.create<FModuleOp>(loc,b.getStringAttr(newName),inner.getConventionAttr(),ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock()); auto instance=b.create<InstanceOp>(loc,inner,"sim");
  for (auto [i,n]:llvm::enumerate(inputNames)) {
    auto p=ports[i]; Value a=wrapper.getBodyBlock()->getArgument(i),v=instance.getResult(old.at(n.str()));
    b.create<ConnectOp>(loc,p.direction==Direction::In?v:a,p.direction==Direction::In?a:v);
  }
  auto field=[&](Value v,StringRef n)->Value{return b.create<SubfieldOp>(loc,v,n);};
  for(unsigned i=inputNames.size();i<ports.size();++i)for(auto ch:{"aw","w","ar","b","r"}) {
    Value channel=field(wrapper.getArgument(i),ch);bool response=StringRef(ch)=="b"||StringRef(ch)=="r";
    b.create<StrictConnectOp>(loc,field(channel,response?"ready":"valid"),
      b.create<ConstantOp>(loc,UIntType::get(ctx,1),APInt(1,0)));
    if(!response)b.create<ConnectOp>(loc,field(channel,"bits"),b.create<InvalidValueOp>(loc,field(channel,"bits").getType()));
  }
  std::string op="~"+oldName.str(),np="~"+newName.str(),mp="|"+oldName.str()+">";
  std::function<Attribute(Attribute)> retarget=[&](Attribute a)->Attribute {
    if (auto s=dyn_cast<StringAttr>(a)) {
      auto v=s.getValue(); if (v==op) return b.getStringAttr(np); if (!v.consume_front(op+"|")) return a;
      std::string suffix="|"+v.str(); StringRef ref(suffix);
      if (ref.consume_front(mp)) {
        auto end=ref.find_first_of(".["); auto root=ref.take_front(end).str();
        auto it=publicNames.find(root);
        if (it!=publicNames.end()) suffix="|"+newName.str()+">"+it->second+ref.drop_front(root.size()).str();
      }
      return b.getStringAttr(np+suffix);
    }
    if (auto xs=dyn_cast<ArrayAttr>(a)) {SmallVector<Attribute> out;for (auto x:xs) out.push_back(retarget(x));return b.getArrayAttr(out);}
    if (auto xs=dyn_cast<DictionaryAttr>(a)) {NamedAttrList out;for (auto x:xs) out.set(x.getName(),retarget(x.getValue()));return out.getDictionary(ctx);}
    return a;
  };
  auto transferred=cast<ArrayAttr>(retarget(raw)); SmallVector<Attribute> annotations(transferred.begin(),transferred.end());
  annotations.push_back(b.getDictionaryAttr({b.getNamedAttr("class",b.getStringAttr(AnnotationClasses::HostClockSource)),b.getNamedAttr("target",b.getStringAttr("~FPGATop|FPGATop>clock"))}));
  circuit->setAttr("rawAnnotations",b.getArrayAttr(annotations)); circuit.setNameAttr(b.getStringAttr(newName));
  return success();
}
