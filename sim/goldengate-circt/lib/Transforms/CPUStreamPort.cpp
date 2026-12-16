// See LICENSE for license details.
// Oracle: FPGATop.cpuManagedAXI4NodeTuple and cpu_managed_axi4 IO <> node.out.
// Required boundary: selected uninstantiated platform or selected/expanded Print B
// wrapper. CPU scalars forward uniquely to the retained child or B queue.
// Required engines: buffered outgoing streams and independently allocated NIC
// sinks. Directional address windows derive from the live stream catalogs.
// Mutation: aggregate 64/512/16 AXI4 slave plus combinational leaf adapter.
// AW/AR metadata and W last are unused; W data is live for the NIC writer.
// No state, buffering, ID adaptation, or protocol gating is added here.
// Annotations: none consumed/produced. Copied targets transfer; CPU scalar
// identities stay on the retained inner module. Existing bodies are preserved.
// Analyses required: none. Rebuild hierarchy analyses after wrapping.
// Output: exact slave ABI and unchanged buffered CPU semantics; no new state.
#include "goldengate/CPUStreamPort.h"
#include "mlir/IR/Builders.h"
#include "goldengate/PlatformGeometry.h"
#include "goldengate/HostMemoryGeometry.h"
#include "circt/Dialect/FIRRTL/FIRRTLUtils.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/Support/MathExtras.h"
#include <functional>
#include <limits>
#include <map>
using namespace mlir;
using namespace circt::firrtl;
LogicalResult goldengate::assembleCPUStreamPort(CircuitOp circuit,
                                               std::string &error) {
  bool memory;
  if(failed(getHostMemoryEnabled(circuit,memory,error)))return failure();
  return attachCPUStreamPort(circuit, !memory ? "GGControlMasterWrapper" : circuit.getName()=="GGHostMemoryCrossbarWrapper"?
                             "GGHostMemoryCrossbarWrapper":"GGHostMemoryPlatformWrapper",
                             "GGCPUStreamPlatformWrapper", error);
}

LogicalResult goldengate::attachCPUStreamPort(CircuitOp circuit,
    StringRef oldName, StringRef newName, std::string &error) {
  unsigned cpuIDBits, cpuDataBits;
  if (failed(getCPUManagedIDBits(circuit, cpuIDBits, error)) ||
      failed(getCPUManagedDataBits(circuit, cpuDataBits, error))) return failure();
  bool memory;
  if(failed(getHostMemoryEnabled(circuit,memory,error)))return failure();
  bool memoryless=!memory&&oldName=="GGControlMasterWrapper";
  bool selected = oldName == "GGSelectedPrintCPUStreamWriteResponseBufferWrapper";
  bool print = selected || oldName == "GGPrintCPUStreamWriteResponseBufferWrapper";
  bool nic = oldName == "GGNICLoopbackCPUStreamWriteResponseBufferWrapper";
  bool crossbar = oldName == "GGHostMemoryCrossbarWrapper";
  if (oldName != "GGHostMemoryPlatformWrapper" && !print && !nic && !crossbar && !memoryless) {
    error = "CPU stream platform adapter requires a supported selected boundary";
    return failure();
  }
  constexpr StringLiteral helperName="GGCPUStreamPortAdapter";
  auto reject=[&](StringRef s){error=s.str();return failure();};
  FModuleOp inner,read,write;
  for(auto m:circuit.getOps<FModuleLike>()) {
    auto n=m.getModuleName();if(n==newName||n==helperName)return reject("CPU stream platform adapter already exists");
    auto f=dyn_cast<FModuleOp>(m.getOperation());if(!f)continue;
    if(n==oldName)inner=f;if(n=="GGCPUStreamRead")read=f;
    // Catalog composition preserves the writer's module identity. Its
    // stream contract, rather than its generated name, identifies this engine.
    if(auto count=f->getAttrOfType<IntegerAttr>("goldengate.fromHostCPUStreamCount")) {
      if(write||count.getInt()<0)return reject("CPU stream platform adapter requires one writer with a nonnegative sink count");
      write=f;
    }
  }
  auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  auto addr=read?read->getAttrOfType<IntegerAttr>("goldengate.streamAddressSpaceBits"):IntegerAttr();
  auto sinks=write?write->getAttrOfType<IntegerAttr>("goldengate.fromHostCPUStreamCount"):IntegerAttr();
  bool incoming = sinks && sinks.getInt() > 0;
  auto writeAddr=write?write->getAttrOfType<IntegerAttr>("goldengate.streamAddressSpaceBits"):IntegerAttr();
  if(circuit.getName()!=oldName||!inner||!raw||!addr||!sinks||
      (incoming && (print || !writeAddr)))
    return reject("CPU stream platform adapter requires the recorded buffered Rocket/NIC boundary and annotations");
  auto sources=read->getAttrOfType<ArrayAttr>("goldengate.sourceStreams");
  auto targets=write->getAttrOfType<ArrayAttr>("goldengate.sinkStreams");
  // New platform compositions carry the actual transport allocation. Validate
  // each direction independently: a mixed TracerV/Print/NIC source list need
  // not have the NIC sink count, ordering, or address-window size.
  auto validCatalog=[&](ArrayAttr rows,IntegerAttr bits,bool required)->bool {
    if(!rows||rows.empty())return !required;
    if(!bits||bits.getInt()<6||bits.getInt()>31)return false;
    uint64_t window=uint64_t(1)<<bits.getInt(),maxDepth=0;
    llvm::StringSet<> names,ports;
    for(auto [i,a]:llvm::enumerate(rows)) {
      auto row=dyn_cast<DictionaryAttr>(a);
      auto name=row?row.getAs<StringAttr>("name"):StringAttr{};
      auto port=row?row.getAs<StringAttr>("port"):StringAttr{};
      auto index=row?row.getAs<IntegerAttr>("index"):IntegerAttr{};
      auto depth=row?row.getAs<IntegerAttr>("depth"):IntegerAttr{};
      auto bytes=row?row.getAs<IntegerAttr>("widthBytes"):IntegerAttr{};
      auto base=row?row.getAs<IntegerAttr>("bufferBaseAddress"):IntegerAttr{};
      if(!name||name.getValue().empty()||!names.insert(name.getValue()).second||
          !port||port.getValue().empty()||!ports.insert(port.getValue()).second||
          !index||index.getInt()!=int64_t(i)||!depth||depth.getInt()<=0||
          uint64_t(depth.getInt())>uint64_t(std::numeric_limits<int32_t>::max())/64||
          !bytes||bytes.getInt()!=64||!base||
          i>uint64_t(std::numeric_limits<int32_t>::max())/window||
          base.getInt()!=int64_t(i*window))return false;
      maxDepth=std::max(maxDepth,uint64_t(depth.getInt()));
    }
    return llvm::Log2_64_Ceil(maxDepth*64)==unsigned(bits.getInt());
  };
  if(sources||targets) {
    if(!validCatalog(sources,addr,true)||!validCatalog(targets,writeAddr,incoming)||
        (targets&&targets.size()!=uint64_t(sinks.getInt())))
      return reject("CPU stream platform requires complete independent live directional allocations");
  } else if(addr.getInt()!=(nic?18:19)||sinks.getInt()>1||
      (incoming&&writeAddr.getInt()!=18)) {
    // Retain the historical scalar-only profile for old saved boundaries;
    // expanded designs must supply allocation metadata, never infer it.
    return reject("expanded CPU stream platform requires live directional catalogs");
  }
  if(nic) {
    if(!incoming||!sources||!targets||sources.size()!=targets.size()||targets.size()!=uint64_t(sinks.getInt()))
      return reject("selected NIC platform requires a complete paired directional stream catalog");
    for(bool from:{false,true})for(auto [i,a]:llvm::enumerate(from?targets:sources)) {
      auto row=dyn_cast<DictionaryAttr>(a);auto index=row?row.getAs<IntegerAttr>("index"):IntegerAttr{};
      auto depth=row?row.getAs<IntegerAttr>("depth"):IntegerAttr{};
      auto bytes=row?row.getAs<IntegerAttr>("widthBytes"):IntegerAttr{};
      auto name=row?row.getAs<StringAttr>("name"):StringAttr{};
      if(!index||index.getInt()!=int64_t(i)||!depth||depth.getInt()!=3072||!bytes||bytes.getInt()!=64||
          !name||name.getValue()!="SIMPLENICBRIDGEMODULE_"+std::to_string(i)+(from?"_from_cpu_stream":"_to_cpu_stream"))
        return reject("selected NIC platform stream identity, order or geometry differs");
    }
  }
  auto *ctx=circuit.getContext();OpBuilder b(ctx);auto loc=circuit.getLoc();
  auto uint=[&](unsigned w){return UIntType::get(ctx,w,false);};
  struct Leaf {StringRef name;unsigned width;Direction direction;};
  SmallVector<Leaf> leaves{
    {"ar_ready",1,Direction::Out},{"ar_valid",1,Direction::In},
    {"ar_bits_id",cpuIDBits,Direction::In},{"ar_bits_addr",64,Direction::In},
    {"ar_bits_len",8,Direction::In},{"ar_bits_size",3,Direction::In},
    {"r_ready",1,Direction::In},{"r_valid",1,Direction::Out},
    {"r_bits_id",cpuIDBits,Direction::Out},{"r_bits_data",cpuDataBits,Direction::Out},
    {"r_bits_last",1,Direction::Out},{"r_bits_resp",2,Direction::Out},
    {"aw_ready",1,Direction::Out},{"aw_valid",1,Direction::In},
    {"aw_bits_id",cpuIDBits,Direction::In},{"aw_bits_size",3,Direction::In},
    {"w_ready",1,Direction::Out},{"w_valid",1,Direction::In},
    {"w_bits_strb",cpuDataBits / 8,Direction::In},{"b_valid",1,Direction::Out},
    {"b_bits_id",cpuIDBits,Direction::Out},{"b_bits_resp",2,Direction::Out},
    {"b_ready",1,Direction::In},{"aw_bits_addr",64,Direction::In},{"aw_bits_len",8,Direction::In}};
  if(incoming)leaves.push_back({"w_bits_data",cpuDataBits,Direction::In});
  std::map<std::string,unsigned> old,consumed,copied;
  for(auto [i,p]:llvm::enumerate(inner.getPorts())) {
    auto n=p.name.getValue();old[n.str()]=i;
    if(n=="cpu_managed_axi4"||n.contains("from_cpu_stream"))return reject("CPU stream platform boundary already exists or has unconsumed incoming streams");
    if(n.starts_with("cpu_stream_")) {
      bool found=false;
      for(auto leaf:leaves)if(n=="cpu_stream_"+leaf.name.str()&&p.type==uint(leaf.width)&&p.direction==leaf.direction){found=true;consumed[n.str()]=i;break;}
      if(!found)return reject("CPU stream platform adapter requires exact U250 scalar widths/directions and no extra stream fields");
    }
  }
  if(consumed.size()!=std::size(leaves)||!old.count("hostClock")||!old.count("hostReset")||(!selected && !nic && !memoryless && !old.count("mem_0")))
    return reject("CPU stream platform adapter requires all profile CPU scalar fields, host clock/reset and memory");
  auto cp=inner.getPorts()[old.at("hostClock")],rp=inner.getPorts()[old.at("hostReset")];
  if(cp.type!=ClockType::get(ctx)||cp.direction!=Direction::In||rp.type!=uint(1)||rp.direction!=Direction::In)
    return reject("CPU stream platform adapter requires host clock/reset inputs");
  bool used=false;circuit.walk([&](InstanceOp i){used|=i.getModuleName()==oldName;});
  InstanceOp sim,companion;unsigned instances=0;
  for(auto i:inner.getOps<InstanceOp>()) {
    ++instances;
    if(memoryless&&i.getName()=="sim")sim=i;
    if(i.getName()=="sim" && (crossbar ?
        (i.getModuleName()=="GGFASEDAddressTranslationWrapper"||i.getModuleName()=="GGPrintLoadMemWrapper") :
        i.getModuleName()==(nic ? "GGNICLoopbackCPUStreamResponseBufferWrapper" : print ?
        (selected ? "GGSelectedPrintCPUStreamResponseBufferWrapper" : "GGPrintCPUStreamResponseBufferWrapper") : "GGHostMemoryReadResponseWrapper"))) sim=i;
    if(i.getName()==(crossbar?"memory_crossbar":print||nic ? "bQueue" : "memory_port") &&
        i.getModuleName()==(crossbar?"GGHostMemoryCrossbar":print||nic ? "GGCPUStreamBQueue2" : "GGHostMemoryPortAdapter")) companion=i;
  }
  if(used||instances!=(memoryless?1u:2u)||!sim||(!memoryless&&!companion))
    return reject("CPU stream platform adapter requires the unique selected wrapper and retained companion");
  auto arg=[&](FModuleOp m,unsigned i){return m.getBodyBlock()->getArgument(i);};
  auto childPort=[](InstanceOp i,StringRef n)->Value {
    for(auto [j,p]:llvm::enumerate(i.getPortNames()))
      if(cast<StringAttr>(p).getValue()==n)return i.getResult(j);
    return {};
  };
  // Compare SSA roots plus FIRRTL field IDs, so repeated subfield operations
  // cannot conceal a duplicate driver. The Print boundary buffers B here;
  // all other scalars forward directly to the retained sim child.
  for(auto leaf:leaves) {
    auto n="cpu_stream_"+leaf.name.str();Value a=arg(inner,consumed.at(n));
    if(!a.hasOneUse())return reject("CPU stream scalar requires one exact forwarding connection");
    Value peerRoot=childPort(sim,n);unsigned fieldID=0;
    if((print||nic) && leaf.name.starts_with("b_")) {
      peerRoot=childPort(companion,"deq");
      if(!peerRoot)return reject("CPU stream platform requires the retained B dequeue bundle");
      Type type=peerRoot.getType();
      auto select=[&](StringRef field)->bool {
        auto bundle=dyn_cast<BundleType>(type);if(!bundle)return false;
        auto index=bundle.getElementIndex(field);if(!index)return false;
        fieldID+=bundle.getFieldID(*index);type=bundle.getElementType(*index);return true;
      };
      auto rest=leaf.name.drop_front(2);
      if(rest.starts_with("bits_")) {
        if(!select("bits")||!select(rest.drop_front(5)))
          return reject("CPU stream platform requires the exact B payload fields");
      } else if(!select(rest))return reject("CPU stream platform requires B ready/valid");
      if(type!=a.getType())return reject("CPU stream platform requires matching B leaf widths");
    } else if(!peerRoot || peerRoot.getType()!=a.getType())
      return reject("CPU stream platform requires matching retained child ports");
    auto peer=circt::FieldRef(peerRoot,fieldID),outer=getFieldRefFromValue(a);
    auto d=leaf.direction==Direction::In?peer:outer;
    auto s=leaf.direction==Direction::In?outer:peer;
    unsigned drivers=0,matches=0;
    for(auto &op:inner.getBodyBlock()->getOperations())
      if(isa<ConnectOp,StrictConnectOp>(op)&&getFieldRefFromValue(op.getOperand(0))==d) {
        ++drivers;matches+=getFieldRefFromValue(op.getOperand(1))==s && op.getOperand(0).getType()==a.getType() &&
            op.getOperand(1).getType()==a.getType();
      }
    if(drivers!=1||matches!=1)return reject("CPU stream scalar requires a unique direct child or buffered B binding");
  }
  // All rejection paths precede mutation. Generate ordinary FIRRTL operations.
  auto token=[&](ArrayRef<std::pair<StringRef,unsigned>> fs){
    SmallVector<BundleType::BundleElement> es;for(auto [n,w]:fs)es.push_back({b.getStringAttr(n),false,uint(w)});
    return BundleType::get(ctx,{{b.getStringAttr("ready"),true,uint(1)},
      {b.getStringAttr("valid"),false,uint(1)},{b.getStringAttr("bits"),false,BundleType::get(ctx,es)}});
  };
  auto address=token({{"id",cpuIDBits},{"addr",64},{"len",8},{"size",3},{"burst",2},{"lock",1},{"cache",4},{"prot",3},{"qos",4}});
  auto master=BundleType::get(ctx,{{b.getStringAttr("aw"),false,address},
    {b.getStringAttr("w"),false,token({{"data",cpuDataBits},{"strb",cpuDataBits / 8},{"last",1}})},
    {b.getStringAttr("b"),true,token({{"id",cpuIDBits},{"resp",2}})},
    {b.getStringAttr("ar"),false,address},
    {b.getStringAttr("r"),true,token({{"id",cpuIDBits},{"data",cpuDataBits},{"resp",2},{"last",1}})}});
  SmallVector<PortInfo> hp{{b.getStringAttr("cpu_managed_axi4"),master,Direction::In}};
  for(auto leaf:leaves)hp.push_back({b.getStringAttr("stream_"+leaf.name.str()),uint(leaf.width),leaf.direction==Direction::In?Direction::Out:Direction::In});
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto helper=b.create<FModuleOp>(loc,b.getStringAttr(helperName),ConventionAttr::get(ctx,Convention::Internal),hp);
  b.setInsertionPointToStart(helper.getBodyBlock());
  auto field=[&](Value v,StringRef n)->Value{return b.create<SubfieldOp>(loc,v,n);};
  for(auto [i,leaf]:llvm::enumerate(leaves)) {
    auto path=leaf.name.split('_');Value v=field(arg(helper,0),path.first);
    if(path.second.starts_with("bits_")){v=field(v,"bits");v=field(v,path.second.drop_front(5));}else v=field(v,path.second);
    Value scalar=arg(helper,i+1);
    b.create<StrictConnectOp>(loc,leaf.direction==Direction::In?scalar:v,leaf.direction==Direction::In?v:scalar);
  }
  SmallVector<PortInfo> ports;
  for(auto p:inner.getPorts())if(!consumed.count(p.name.getValue().str())){copied[p.name.getValue().str()]=ports.size();ports.push_back(p);}
  unsigned pi=ports.size();ports.push_back({b.getStringAttr("cpu_managed_axi4"),master,Direction::In});
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper=b.create<FModuleOp>(loc,b.getStringAttr(newName),inner.getConventionAttr(),ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto child=b.create<InstanceOp>(loc,inner,"sim"),adapter=b.create<InstanceOp>(loc,helper,"cpu_port");
  for(auto [n,i]:copied) {
    auto p = inner.getPortDirection(old.at(n));Value v=child.getResult(old.at(n)),a=arg(wrapper,i);
    b.create<ConnectOp>(loc,p==Direction::In?v:a,p==Direction::In?a:v);
  }
  b.create<ConnectOp>(loc,adapter.getResult(0),arg(wrapper,pi));
  for(auto [i,leaf]:llvm::enumerate(leaves)) {
    Value v=child.getResult(consumed.at("cpu_stream_"+leaf.name.str())),a=adapter.getResult(i+1);
    b.create<StrictConnectOp>(loc,leaf.direction==Direction::In?v:a,leaf.direction==Direction::In?a:v);
  }
  std::string op="~"+oldName.str(),np="~"+newName.str(),mp="|"+oldName.str()+">";
  std::function<Attribute(Attribute)> retarget=[&](Attribute a)->Attribute {
    if(auto s=dyn_cast<StringAttr>(a)) {
      auto v=s.getValue();if(v==op)return b.getStringAttr(np);if(!v.consume_front(op+"|"))return a;
      std::string suffix="|"+v.str();StringRef ref(suffix);
      if(ref.consume_front(mp)) {
        auto root=ref.take_front(ref.find_first_of(".[")).str();
        if(copied.count(root))suffix.replace(0,mp.size(),"|"+newName.str()+">");
      }
      return b.getStringAttr(np+suffix);
    }
    if(auto xs=dyn_cast<ArrayAttr>(a)){SmallVector<Attribute> out;for(auto x:xs)out.push_back(retarget(x));return b.getArrayAttr(out);}
    if(auto xs=dyn_cast<DictionaryAttr>(a)){NamedAttrList out;for(auto x:xs)out.set(x.getName(),retarget(x.getValue()));return out.getDictionary(ctx);}
    return a;
  };
  circuit->setAttr("rawAnnotations",retarget(raw));circuit.setNameAttr(b.getStringAttr(newName));return success();
}
