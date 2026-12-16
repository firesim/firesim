// See LICENSE for license details.
// AXI4Buffer, AXI4Xbar/AXI4Arbiter, TLArbiter.roundRobin, AXI4IdIndexer.
#include "goldengate/FPGAManagedStreamFabric.h"
#include "goldengate/FPGAManagedStreamEngine.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Verifier.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/Support/MathExtras.h"
#include <map>
#include <functional>
#include <algorithm>
#include <cstdint>
using namespace mlir;
using namespace circt::firrtl;
namespace {
struct Packet {Value valid,ready,bits;};
struct FabricBuilder {
  CircuitOp circuit;const goldengate::FPGAManagedStreamFabricOptions &p;
  OpBuilder b;Location loc;FModuleOp top;unsigned logicalBits,wideBits,physicalBits,echoBits;
  std::map<std::pair<unsigned,bool>,FModuleOp> queues;
  FabricBuilder(CircuitOp c,const goldengate::FPGAManagedStreamFabricOptions &p)
      :circuit(c),p(p),b(c.getContext()),loc(c.getLoc()),
       logicalBits(llvm::Log2_32_Ceil(p.sources)),wideBits(std::max(1u,logicalBits)),
       physicalBits(std::max(1u,p.physicalIDBits)),echoBits(logicalBits>p.physicalIDBits?logicalBits-p.physicalIDBits:0){}
  UIntType u(unsigned w){return UIntType::get(b.getContext(),w,false);}
  Value k(unsigned w,uint64_t n){return b.create<ConstantOp>(loc,u(w),APInt(w,n));}
  Value f(Value v,StringRef n){return b.create<SubfieldOp>(loc,v,n);}
  void set(Value d,Value s){b.create<StrictConnectOp>(loc,d,s);}
  Value And(Value a,Value c){return b.create<AndPrimOp>(loc,a,c);}
  Value Or(Value a,Value c){return b.create<OrPrimOp>(loc,a,c);}
  Value Not(Value a){return b.create<NotPrimOp>(loc,a);}
  Value eq(Value a,Value c){return b.create<EQPrimOp>(loc,a,c);}
  Value bits(Value a,unsigned hi,unsigned lo=0){return b.create<BitsPrimOp>(loc,a,hi,lo);}
  Value cat(Value a,Value c){return b.create<CatPrimOp>(loc,a,c);}
  Value mux(Value c,Value y,Value n){return b.create<MuxPrimOp>(loc,c,y,n);}
  Value resize(Value a,unsigned w){unsigned old=*cast<UIntType>(a.getType()).getWidth();if(old>w)return bits(a,w-1);if(old<w)return b.create<PadPrimOp>(loc,a,w);return a;}
  Value wire(Type t,StringRef n){return b.create<WireOp>(loc,t,n).getResult();}
  Value reg(unsigned w,StringRef n,uint64_t initial=0){return b.create<RegResetOp>(loc,u(w),top.getArgument(0),top.getArgument(1),k(w,initial),n).getResult();}
  BundleType payload(ArrayRef<std::pair<StringRef,unsigned>> fields){SmallVector<BundleType::BundleElement> es;for(auto [n,w]:fields)es.push_back({b.getStringAttr(n),false,u(w)});return BundleType::get(b.getContext(),es);}
  BundleType token(Type t){return BundleType::get(b.getContext(),{{b.getStringAttr("ready"),true,u(1)},{b.getStringAttr("valid"),false,u(1)},{b.getStringAttr("bits"),false,cast<FIRRTLBaseType>(t)}});}
  BundleType master(unsigned id,bool echo=false){
    auto address=payload({{"id",id},{"addr",p.addressBits},{"len",8},{"size",3},{"burst",2},{"lock",1},{"cache",4},{"prot",3},{"qos",4}});
    auto response=payload({{"id",id},{"resp",2}}),read=payload({{"id",id},{"data",512},{"resp",2},{"last",1}});
    if(echo&&echoBits){
      auto extend=[&](BundleType t){SmallVector<BundleType::BundleElement> es(t.getElements());es.push_back({b.getStringAttr("echo"),false,payload({{"extra_id",echoBits}})});return BundleType::get(b.getContext(),es);};
      address=extend(address);response=extend(response);read=extend(read);
    }
    return BundleType::get(b.getContext(),{{b.getStringAttr("aw"),false,token(address)},
      {b.getStringAttr("w"),false,token(payload({{"data",512},{"strb",64},{"last",1}}))},
      {b.getStringAttr("b"),true,token(response)},{b.getStringAttr("ar"),false,token(address)},
      {b.getStringAttr("r"),true,token(read)}});
  }
  Packet packet(Value v){return {f(v,"valid"),f(v,"ready"),f(v,"bits")};}
  Packet temporary(BundleType t,StringRef n){return {wire(u(1),n.str()+"_valid"),wire(u(1),n.str()+"_ready"),wire(t,n.str()+"_bits")};}
  unsigned width(BundleType t){unsigned w=0;for(auto e:t.getElements())w+=*cast<UIntType>(e.type).getWidth();return w;}
  Value pack(Value v){Value out;for(auto e:cast<BundleType>(v.getType()).getElements())out=out?cat(out,f(v,e.name)):f(v,e.name);return out;}
  void unpack(Value d,Value v){unsigned lo=0;for(auto e:llvm::reverse(cast<BundleType>(d.getType()).getElements())){unsigned w=*cast<UIntType>(e.type).getWidth();set(f(d,e.name),bits(v,lo+w-1,lo));lo+=w;}}
  void copy(Value d,Value s){for(auto e:cast<BundleType>(d.getType()).getElements())set(f(d,e.name),resize(f(s,e.name),*cast<UIntType>(e.type).getWidth()));}
  FModuleOp queue(unsigned w,bool flow){
    auto key=std::make_pair(w,flow);if(queues.count(key))return queues.at(key);
    auto saved=b.saveInsertionPoint();b.setInsertionPointToEnd(circuit.getBodyBlock());
    auto q=b.create<FModuleOp>(loc,b.getStringAttr(p.moduleName+(flow?"Flow2_":"Queue2_")+std::to_string(w)),ConventionAttr::get(b.getContext(),Convention::Internal),
      ArrayRef<PortInfo>{{b.getStringAttr("clock"),ClockType::get(b.getContext()),Direction::In},
        {b.getStringAttr("reset"),u(1),Direction::In},{b.getStringAttr("enq"),token(u(w)),Direction::In},{b.getStringAttr("deq"),token(u(w)),Direction::Out}});
    queues[key]=q;auto old=top;top=q;b.setInsertionPointToStart(q.getBodyBlock());
    auto ep=reg(1,"enq_ptr"),dp=reg(1,"deq_ptr"),full=reg(1,"maybe_full"),same=eq(ep,dp);
    auto empty=And(same,Not(full)),ready=Not(And(same,full));
    auto enq=packet(q.getArgument(2)),deq=packet(q.getArgument(3));auto valid=flow?Or(Not(empty),enq.valid):Not(empty);
    Value push=And(ready,enq.valid),pop=And(valid,deq.ready);
    if(flow){push=And(push,Not(And(empty,deq.ready)));pop=And(pop,Not(empty));}
    set(enq.ready,ready);set(deq.valid,valid);set(ep,mux(push,Not(ep),ep));set(dp,mux(pop,Not(dp),dp));
    set(full,mux(b.create<XorPrimOp>(loc,push,pop),push,full));
    SmallVector<Type> ts{MemOp::getTypeForPort(2,u(w),MemOp::PortKind::Read),MemOp::getTypeForPort(2,u(w),MemOp::PortKind::Write)};
    SmallVector<Attribute> ns{b.getStringAttr("read"),b.getStringAttr("write")};auto ram=b.create<MemOp>(loc,ts,0,1,2,RUWAttr::Undefined,ns,"ram");
    auto rd=ram.getResult(0),wr=ram.getResult(1);set(f(rd,"clk"),q.getArgument(0));set(f(rd,"en"),k(1,1));set(f(rd,"addr"),dp);
    set(f(wr,"clk"),q.getArgument(0));set(f(wr,"en"),push);set(f(wr,"addr"),ep);set(f(wr,"mask"),k(1,1));set(f(wr,"data"),enq.bits);
    set(deq.bits,flow?mux(empty,enq.bits,f(rd,"data")):f(rd,"data"));
    top=old;b.restoreInsertionPoint(saved);return q;
  }
  InstanceOp queueInstance(unsigned w,bool flow,StringRef n){auto q=queue(w,flow);auto i=b.create<InstanceOp>(loc,q,n);set(i.getResult(0),top.getArgument(0));set(i.getResult(1),top.getArgument(1));return i;}
  void buffer(Packet src,Packet dst,StringRef n){auto q=queueInstance(width(cast<BundleType>(src.bits.getType())),false,n);auto enq=packet(q.getResult(2)),deq=packet(q.getResult(3));set(enq.valid,src.valid);set(src.ready,enq.ready);set(enq.bits,pack(src.bits));set(dst.valid,deq.valid);set(deq.ready,dst.ready);unpack(dst.bits,deq.bits);}
  void select(Value d,ArrayRef<Packet> sources,Value selected){for(auto e:cast<BundleType>(d.getType()).getElements()){unsigned w=*cast<UIntType>(e.type).getWidth();Value value=k(w,0);for(auto [i,s]:llvm::enumerate(sources))value=Or(value,mux(bits(selected,i,i),resize(f(s.bits,e.name),w),k(w,0)));set(f(d,e.name),value);}}
  Value arbitrate(Packet sink,ArrayRef<Packet> src,StringRef name){
    unsigned n=src.size();if(n==1){set(sink.valid,src[0].valid);set(src[0].ready,sink.ready);copy(sink.bits,src[0].bits);return k(1,1);}
    auto idle=reg(1,name.str()+"_idle",1),state=reg(n,name.str()+"_state");
    auto all=b.create<ConstantOp>(loc,u(n),APInt::getAllOnes(n));
    Value mask=b.create<RegResetOp>(loc,u(n),top.getArgument(0),top.getArgument(1),all,name.str()+"_mask").getResult();
    Value valids=src[0].valid;for(unsigned i=1;i<n;i++)valids=cat(src[i].valid,valids);auto any=Not(eq(valids,k(n,0)));
    Value spread=cat(And(valids,Not(mask)),valids);
    for(unsigned shift=1;shift<n;shift*=2)spread=Or(spread,cat(k(shift,0),bits(spread,2*n-1,shift)));
    auto unready=Or(cat(k(1,0),bits(spread,2*n-1,1)),cat(mask,k(n,0)));
    auto readys=Not(And(bits(unready,2*n-1,n),bits(unready,n-1))),winner=And(readys,valids);
    Value prefix=k(1,0),unique=k(1,1);
    for(unsigned i=0;i<n;i++){auto bit=bits(winner,i,i);unique=And(unique,Or(Not(prefix),Not(bit)));prefix=Or(prefix,bit);}
    b.create<AssertOp>(loc,top.getArgument(0),unique,Not(top.getArgument(1)),name.str()+" has multiple winners",ValueRange{},"");
    b.create<AssertOp>(loc,top.getArgument(0),Or(Not(any),prefix),Not(top.getArgument(1)),name.str()+" has no winner",ValueRange{},"");
    Value nextMask=winner;for(unsigned shift=1;shift<n;shift*=2)nextMask=Or(nextMask,cat(bits(nextMask,n-shift-1),k(shift,0)));
    set(mask,mux(And(idle,any),nextMask,mask));auto selected=mux(idle,winner,state),allowed=mux(idle,readys,state);set(state,selected);
    Value held=k(1,0);for(unsigned i=0;i<n;i++){held=Or(held,And(bits(state,i,i),src[i].valid));set(src[i].ready,And(sink.ready,bits(allowed,i,i)));}
    set(sink.valid,mux(idle,any,held));set(idle,mux(And(sink.valid,sink.ready),k(1,1),mux(any,k(1,0),idle)));select(sink.bits,src,selected);return selected;
  }
  FModuleOp build(){
    auto inputType=master(1),wideType=master(wideBits),physicalType=master(physicalBits,true);
    SmallVector<PortInfo> ports{{b.getStringAttr("clock"),ClockType::get(b.getContext()),Direction::In},{b.getStringAttr("reset"),u(1),Direction::In}};
    for(unsigned i=0;i<p.sources;i++)ports.push_back({b.getStringAttr("source_"+std::to_string(i)),inputType,Direction::In});
    ports.push_back({b.getStringAttr("mem"),physicalType,Direction::Out});b.setInsertionPointToEnd(circuit.getBodyBlock());
    top=b.create<FModuleOp>(loc,b.getStringAttr(p.moduleName),ConventionAttr::get(b.getContext(),Convention::Internal),ports);b.setInsertionPointToStart(top.getBodyBlock());
    const StringRef channels[]{"aw","w","b","ar","r"};SmallVector<SmallVector<Packet>> ins(p.sources);SmallVector<Packet> outs;
    for(unsigned i=0;i<p.sources;i++)for(unsigned j=0;j<5;j++){
      auto payloadType=cast<BundleType>(cast<BundleType>(inputType.getElements()[j].type).getElements()[2].type);
      auto core=temporary(payloadType,"input"+std::to_string(i)+"_"+channels[j].str()),external=packet(f(top.getArgument(2+i),channels[j]));ins[i].push_back(core);
      bool response=j==2||j==4;buffer(response?core:external,response?external:core,"inputBuffer"+std::to_string(i)+"_"+channels[j].str());
    }
    Value physical=top.getArgument(2+p.sources);
    for(unsigned j=0;j<5;j++){
      auto payloadType=cast<BundleType>(cast<BundleType>(wideType.getElements()[j].type).getElements()[2].type);
      auto core=temporary(payloadType,"output_"+channels[j].str()),indexed=temporary(payloadType,"indexer_"+channels[j].str());outs.push_back(core);
      auto external=packet(f(physical,channels[j]));bool response=j==2||j==4;
      buffer(response?indexed:core,response?core:indexed,"outputBuffer_"+channels[j].str());
      if(response){
        set(indexed.valid,external.valid);set(external.ready,indexed.ready);
        for(auto e:payloadType.getElements()){
          Value v=f(external.bits,e.name);
          if(e.name=="id"&&echoBits)v=p.physicalIDBits?cat(f(f(external.bits,"echo"),"extra_id"),v):f(f(external.bits,"echo"),"extra_id");
          set(f(indexed.bits,e.name),resize(v,*cast<UIntType>(e.type).getWidth()));
        }
      }else{
        set(external.valid,indexed.valid);set(indexed.ready,external.ready);
        for(auto e:payloadType.getElements()){
          auto v=f(indexed.bits,e.name);unsigned width=*cast<UIntType>(cast<BundleType>(external.bits.getType()).getElement(e.name.getValue())->type).getWidth();
          if(e.name=="id"&&!p.physicalIDBits)set(f(external.bits,e.name),k(width,0));else set(f(external.bits,e.name),resize(v,width));
        }
        if(echoBits&&(j==0||j==3))set(f(f(external.bits,"echo"),"extra_id"),bits(f(indexed.bits,"id"),wideBits-1,p.physicalIDBits));
      }
    }
    SmallVector<Packet> aw,ar,w;
    for(unsigned i=0;i<p.sources;i++){
      for(unsigned j:{0u,3u}){
        auto type=cast<BundleType>(outs[j].bits.getType());auto port=temporary(type,"mapped"+std::to_string(i)+"_"+channels[j].str());
        set(port.valid,ins[i][j].valid);set(ins[i][j].ready,port.ready);
        for(auto e:type.getElements()){
          Value value=resize(f(ins[i][j].bits,e.name),*cast<UIntType>(e.type).getWidth());
          if(e.name=="id")value=Or(value,k(wideBits,p.sources-1-i));set(f(port.bits,e.name),value);
        }
        (j==0?aw:ar).push_back(port);
      }
      w.push_back(ins[i][1]);
    }
    arbitrate(outs[3],ar,"ar");
    if(p.sources==1){arbitrate(outs[0],aw,"aw");set(outs[1].valid,w[0].valid);set(w[0].ready,outs[1].ready);copy(outs[1].bits,w[0].bits);}
    else{
      auto source=queueInstance(p.sources,true,"awSource");auto enq=packet(source.getResult(2)),deq=packet(source.getResult(3));auto latched=reg(1,"aw_latched");
      auto sink=temporary(cast<BundleType>(outs[0].bits.getType()),"awSink");auto admitted=Or(latched,enq.ready);
      set(outs[0].valid,And(sink.valid,admitted));set(sink.ready,And(outs[0].ready,admitted));copy(outs[0].bits,sink.bits);
      auto selected=arbitrate(sink,aw,"aw");set(enq.valid,And(sink.valid,Not(latched)));set(enq.bits,selected);
      set(latched,mux(And(outs[0].valid,outs[0].ready),k(1,0),Or(latched,And(enq.valid,enq.ready))));
      Value wValid=k(1,0);for(unsigned i=0;i<p.sources;i++){wValid=Or(wValid,And(bits(deq.bits,i,i),w[i].valid));set(w[i].ready,And(And(outs[1].ready,deq.valid),bits(deq.bits,i,i)));}
      set(outs[1].valid,And(wValid,deq.valid));select(outs[1].bits,w,deq.bits);set(deq.ready,And(And(wValid,f(outs[1].bits,"last")),outs[1].ready));
    }
    for(unsigned j:{2u,4u}){
      Value ready=k(1,0);
      for(unsigned i=0;i<p.sources;i++){
        auto selected=eq(f(outs[j].bits,"id"),k(wideBits,p.sources-1-i));set(ins[i][j].valid,And(outs[j].valid,selected));
        for(auto e:cast<BundleType>(ins[i][j].bits.getType()).getElements())set(f(ins[i][j].bits,e.name),e.name=="id"?k(1,0):f(outs[j].bits,e.name));
        ready=Or(ready,And(selected,ins[i][j].ready));
      }
      set(outs[j].ready,p.sources==1?ins[0][j].ready:ready);
    }
    top->setAttr("goldengate.fpgaManagedFabric",b.getDictionaryAttr({b.getNamedAttr("sources",b.getI32IntegerAttr(p.sources)),b.getNamedAttr("addressBits",b.getI32IntegerAttr(p.addressBits)),b.getNamedAttr("physicalIDBits",b.getI32IntegerAttr(p.physicalIDBits)),b.getNamedAttr("echoBits",b.getI32IntegerAttr(echoBits))}));return top;
  }
};
} // namespace

LogicalResult goldengate::materializeFPGAManagedStreamFabric(CircuitOp c,
    const FPGAManagedStreamFabricOptions &p,FModuleOp &fabric,std::string &error){
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(!p.sources){fabric={};return success();}
  if(p.moduleName.empty()||StringRef(p.moduleName).contains('\0')||p.moduleName=="FPGAStreamFabricStaging"||p.sources>(unsigned(INT32_MAX)/2)||p.addressBits<12||p.addressBits>64||p.physicalIDBits>30)
    return reject("FPGA stream fabric needs valid source count, identity and source-compatible address/ID geometry");
  OwningOpRef<ModuleOp> root=ModuleOp::create(c.getLoc());OpBuilder b(c.getContext());b.setInsertionPointToStart(root->getBody());
  auto scope=b.create<CircuitOp>(c.getLoc(),b.getStringAttr("FPGAStreamFabricStaging"));b.setInsertionPointToStart(scope.getBodyBlock());
  b.create<FModuleOp>(c.getLoc(),b.getStringAttr("FPGAStreamFabricStaging"),ConventionAttr::get(c.getContext(),Convention::Internal),ArrayRef<PortInfo>{});
  FabricBuilder builder(scope,p);auto result=builder.build();if(failed(verify(*root)))return reject("FPGA stream fabric staging produced invalid FIRRTL");
  llvm::StringSet<> names;for(auto m:c.getOps<FModuleLike>())names.insert(m.getModuleName());SmallVector<FModuleOp> modules;
  for(auto m:scope.getOps<FModuleOp>())if(m.getName()!=scope.getName()){if(!names.insert(m.getName()).second)return reject("FPGA stream fabric symbol already exists");modules.push_back(m);}
  for(auto m:modules)m->moveBefore(c.getBodyBlock(),c.getBodyBlock()->end());fabric=result;return success();
}

LogicalResult goldengate::attachFPGAManagedStreamFabric(CircuitOp c,FModuleOp engine,
    const FPGAManagedStreamFabricOptions &p,std::string &error){
  auto reject=[&](StringRef why){error=why.str();return failure();};
  FPGAManagedStreamEngineParameters parameters;
  if(failed(validateFPGAManagedStreamEngineBinding(c,engine,parameters,error)))return failure();
  if(p.sources!=parameters.sources.size()||!p.sources)
    return reject("FPGA stream fabric source count differs from the live engine allocation");
  auto expectedTop=engine.getName().str()+"Wrapper";
  if(c.getName()!=expectedTop)return reject("Attach FPGA stream fabric immediately after engine source binding");
  FModuleOp inner;
  const std::string wrapperName=p.moduleName+"Wrapper";
  for(auto m:c.getOps<FModuleLike>()){
    if(m.getModuleName()==wrapperName)return reject("FPGA stream fabric wrapper identity already exists");
    if(m.getModuleName()==c.getName())inner=dyn_cast<FModuleOp>(m.getOperation());
  }
  auto raw=c->getAttrOfType<ArrayAttr>("rawAnnotations");if(!inner||!raw)return reject("FPGA stream fabric needs retained annotations and an active top");
  bool used=false;c.walk([&](InstanceOp i){used|=i.getModuleName()==inner.getName();});
  if(used)return reject("FPGA stream fabric needs an uninstantiated active engine binding");
  auto *ctx=c.getContext();OpBuilder b(ctx);auto loc=c.getLoc();auto u=[&](unsigned w){return UIntType::get(ctx,w,false);};
  std::map<std::string,unsigned> ports;for(auto [i,port]:llvm::enumerate(inner.getPorts()))ports[port.name.str()]=i;
  if(ports.count("fpga_managed")||!ports.count("hostClock")||!ports.count("hostReset"))return reject("FPGA stream fabric needs host clocks and a free physical port");
  struct Pin{const char *name;unsigned width;Direction direction;};
  const Pin pins[]{{"aw_ready",1,Direction::In},{"aw_valid",1,Direction::Out},{"aw_bits_id",1,Direction::Out},
    {"aw_bits_addr",64,Direction::Out},{"aw_bits_len",8,Direction::Out},{"aw_bits_size",3,Direction::Out},{"aw_bits_burst",2,Direction::Out},
    {"aw_bits_cache",4,Direction::Out},{"aw_bits_prot",3,Direction::Out},{"aw_bits_qos",4,Direction::Out},{"aw_bits_lock",1,Direction::Out},
    {"w_ready",1,Direction::In},{"w_valid",1,Direction::Out},{"w_bits_data",512,Direction::Out},{"w_bits_strb",64,Direction::Out},{"w_bits_last",1,Direction::Out},
    {"b_ready",1,Direction::Out},{"b_valid",1,Direction::In},{"b_bits_id",1,Direction::In},{"b_bits_resp",2,Direction::In}};
  llvm::StringSet<> consumed;
  for(unsigned i=0;i<p.sources;i++)for(auto pin:pins){
    auto name="fpga_stream_dma_"+std::to_string(i)+"_"+pin.name;auto it=ports.find(name);
    if(it==ports.end()||inner.getPortType(it->second)!=u(pin.width)||inner.getPortDirection(it->second)!=pin.direction)
      return reject("FPGA stream fabric needs the complete typed per-stream DMA boundary");
    consumed.insert(name);
  }
  for(auto port:inner.getPorts())if(port.name.getValue().starts_with("fpga_stream_dma_")&&!consumed.contains(port.name.getValue()))
    return reject("FPGA stream fabric found an unexpected per-stream DMA field");
  FModuleOp fabric;if(failed(materializeFPGAManagedStreamFabric(c,p,fabric,error)))return failure();
  SmallVector<PortInfo> wrapperPorts;SmallVector<unsigned> copied;
  for(auto [i,port]:llvm::enumerate(inner.getPorts()))if(!consumed.contains(port.name.getValue())){wrapperPorts.push_back(port);copied.push_back(i);}
  wrapperPorts.push_back({b.getStringAttr("fpga_managed"),fabric.getPortType(2+p.sources),Direction::Out});
  b.setInsertionPointToEnd(c.getBodyBlock());auto wrapper=b.create<FModuleOp>(loc,b.getStringAttr(wrapperName),inner.getConventionAttr(),wrapperPorts);
  b.setInsertionPointToStart(wrapper.getBodyBlock());auto sim=b.create<InstanceOp>(loc,inner,"sim"),transport=b.create<InstanceOp>(loc,fabric,"fabric");
  auto arg=[&](unsigned i){return wrapper.getArgument(i);};
  auto field=[&](Value v,StringRef name)->Value{return b.create<SubfieldOp>(loc,v,name);};
  auto set=[&](Value d,Value s){b.create<StrictConnectOp>(loc,d,s);};
  auto zero=[&](unsigned w)->Value{return b.create<ConstantOp>(loc,u(w),APInt(w,0));};
  for(auto [i,index]:llvm::enumerate(copied)){
    bool input=inner.getPortDirection(index)==Direction::In;b.create<ConnectOp>(loc,input?sim.getResult(index):arg(i),input?arg(i):sim.getResult(index));
    if(inner.getPortName(index)=="hostClock")set(transport.getResult(0),arg(i));
    if(inner.getPortName(index)=="hostReset")set(transport.getResult(1),arg(i));
  }
  for(unsigned i=0;i<p.sources;i++){
    Value bus=transport.getResult(2+i);
    for(auto pin:pins){
      StringRef name(pin.name);auto channel=name.take_front(name.find('_'));auto tail=name.drop_front(channel.size()+1);Value dest=field(bus,channel);
      if(tail.consume_front("bits_"))dest=field(field(dest,"bits"),tail);else dest=field(dest,tail);
      auto src=sim.getResult(ports.at("fpga_stream_dma_"+std::to_string(i)+"_"+pin.name));
      bool input=pin.direction==Direction::In;
      if(!input&&name=="aw_bits_addr"&&p.addressBits<64)src=b.create<BitsPrimOp>(loc,src,p.addressBits-1,0);
      set(input?src:dest,input?dest:src);
    }
    auto ar=field(bus,"ar");set(field(ar,"valid"),zero(1));
    auto payload=field(ar,"bits");for(auto e:cast<BundleType>(payload.getType()).getElements())set(field(payload,e.name),zero(*cast<UIntType>(e.type).getWidth()));
    set(field(field(bus,"r"),"ready"),zero(1));
  }
  b.create<ConnectOp>(loc,wrapper.getArguments().back(),transport.getResult(2+p.sources));
  const std::string old="~"+c.getName().str(),next="~"+wrapperName,prefix="|"+inner.getName().str()+">";
  std::function<Attribute(Attribute)> retarget=[&](Attribute a)->Attribute{
    if(auto s=dyn_cast<StringAttr>(a)){
      auto v=s.getValue();if(v==old)return b.getStringAttr(next);if(!v.consume_front(old+"|"))return a;
      std::string suffix="|"+v.str();StringRef ref(suffix);
      if(ref.consume_front(prefix)){auto name=ref.take_front(ref.find_first_of(".["));for(auto index:copied)if(name==inner.getPortName(index)){suffix.replace(0,prefix.size(),"|"+wrapperName+">");break;}}
      return b.getStringAttr(next+suffix);
    }
    if(auto arr=dyn_cast<ArrayAttr>(a)){SmallVector<Attribute> out;for(auto v:arr)out.push_back(retarget(v));return b.getArrayAttr(out);}
    if(auto dict=dyn_cast<DictionaryAttr>(a)){SmallVector<NamedAttribute> out;for(auto v:dict)out.emplace_back(v.getName(),retarget(v.getValue()));return b.getDictionaryAttr(out);}return a;
  };
  c->setAttr("rawAnnotations",retarget(raw));c.setName(wrapperName);return success();
}
