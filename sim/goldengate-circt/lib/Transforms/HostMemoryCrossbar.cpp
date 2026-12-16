// See LICENSE for license details.
// Oracle: AXI4Xbar.scala, AXI4Arbiter, TLArbiter.roundRobin and AXI4Buffer.
#include "goldengate/HostMemoryCrossbar.h"
#include "mlir/IR/Builders.h"
#include "llvm/Support/MathExtras.h"
#include <algorithm>
#include <map>
using namespace mlir;
using namespace circt::firrtl;
namespace {
struct Packet { Value valid, ready, bits; };
struct XbarBuilder {
  CircuitOp circuit;
  const goldengate::HostMemoryCrossbarOptions &options;
  OpBuilder b;
  Location loc;
  FModuleOp top;
  unsigned addressBits, inputCount, idBits;
  SmallVector<unsigned> inputIDBits, inputFlights, inputIDCounts, inputStarts;
  SmallVector<SmallVector<Packet>> responseGrantsB, responseGrantsR;
  std::map<std::pair<unsigned,bool>,FModuleOp> queues;
  std::map<std::pair<unsigned,unsigned>,FModuleOp> creditQueues;
  FModuleOp reuseModule;
  XbarBuilder(CircuitOp circuit,const goldengate::HostMemoryCrossbarOptions &options)
      :circuit(circuit),options(options),b(circuit.getContext()),loc(circuit.getLoc()),
       addressBits(options.channelAddressBits+llvm::Log2_64_Ceil(options.channels)) {
    inputIDBits.push_back(1); inputFlights.push_back(8); inputIDCounts.push_back(1);
    auto targets=options.targets;
    if(targets.empty())targets.push_back({4,options.fasedMaxFlightPerID});
    for(auto target:targets) {
      inputIDBits.push_back(target.idBits); inputFlights.push_back(target.maxFlightPerID);
      inputIDCounts.push_back(1u<<target.idBits);
    }
    inputCount=inputIDBits.size();inputStarts.resize(inputCount);
    // TLXbar.assignRanges: stable ascending size sort, suffix sum, restore order.
    SmallVector<unsigned> order;for(unsigned i=0;i<inputCount;++i)order.push_back(i);
    std::stable_sort(order.begin(),order.end(),[&](unsigned x,unsigned y){return inputIDCounts[x]<inputIDCounts[y];});
    unsigned total=0;for(auto i:llvm::reverse(order)){inputStarts[i]=total;total+=inputIDCounts[i];}
    idBits=std::max(1u,unsigned(llvm::Log2_64_Ceil(total)));
    responseGrantsB.resize(inputCount);responseGrantsR.resize(inputCount);
  }
  UIntType u(unsigned n) { return UIntType::get(b.getContext(),n,false); }
  Value k(unsigned n,uint64_t value) { return b.create<ConstantOp>(loc,u(n),APInt(n,value)); }
  Value f(Value v,StringRef name) { return b.create<SubfieldOp>(loc,v,name); }
  void c(Value d,Value s) { b.create<StrictConnectOp>(loc,d,s); }
  Value a(Value x,Value y) { return b.create<AndPrimOp>(loc,x,y); }
  Value o(Value x,Value y) { return b.create<OrPrimOp>(loc,x,y); }
  Value inv(Value x) { return b.create<NotPrimOp>(loc,x); }
  Value mux(Value s,Value x,Value y) { return b.create<MuxPrimOp>(loc,s,x,y); }
  Value eq(Value x,Value y) { return b.create<EQPrimOp>(loc,x,y); }
  Value bits(Value x,unsigned hi,unsigned lo=0) { return b.create<BitsPrimOp>(loc,x,hi,lo); }
  Value cat(Value x,Value y) { return b.create<CatPrimOp>(loc,x,y); }
  Value wire(Type t,StringRef name) { return b.create<WireOp>(loc,t,name).getResult(); }
  Value reg(unsigned width,StringRef name,bool reset=true,uint64_t init=0) {
    if(!reset)return b.create<RegOp>(loc,u(width),top.getArgument(0),name).getResult();
    return b.create<RegResetOp>(loc,u(width),top.getArgument(0),top.getArgument(1),k(width,init),name).getResult();
  }
  Value resize(Value value,unsigned width) {
    unsigned old=*cast<UIntType>(value.getType()).getWidth();
    if(old>width)return bits(value,width-1);
    if(old<width)return b.create<PadPrimOp>(loc,value,width);
    return value;
  }
  BundleType payload(ArrayRef<std::pair<StringRef,unsigned>> fields) {
    SmallVector<BundleType::BundleElement> elements;
    for(auto [name,width]:fields)elements.push_back({b.getStringAttr(name),false,u(width)});
    return BundleType::get(b.getContext(),elements);
  }
  BundleType token(Type type) {
    return BundleType::get(b.getContext(),{{b.getStringAttr("ready"),true,u(1)},
      {b.getStringAttr("valid"),false,u(1)},{b.getStringAttr("bits"),false,cast<FIRRTLBaseType>(type)}});
  }
  BundleType master(unsigned id,unsigned addr) {
    auto address=token(payload({{"id",id},{"addr",addr},{"len",8},{"size",3},
      {"burst",2},{"lock",1},{"cache",4},{"prot",3},{"qos",4}}));
    return BundleType::get(b.getContext(),{{b.getStringAttr("aw"),false,address},
      {b.getStringAttr("w"),false,token(payload({{"data",64},{"strb",8},{"last",1}}))},
      {b.getStringAttr("b"),true,token(payload({{"id",id},{"resp",2}}))},
      {b.getStringAttr("ar"),false,address},
      {b.getStringAttr("r"),true,token(payload({{"id",id},{"data",64},{"resp",2},{"last",1}}))}});
  }
  Packet from(Value channel) { return {f(channel,"valid"),f(channel,"ready"),f(channel,"bits")}; }
  Packet temporary(BundleType type,StringRef name) {
    return {wire(u(1),name.str()+"_valid"),wire(u(1),name.str()+"_ready"),
      wire(type,name.str()+"_bits")};
  }
  unsigned width(BundleType type) {
    unsigned total=0;for(auto e:type.getElements())total+=*cast<UIntType>(e.type).getWidth();return total;
  }
  Value pack(Value value) {
    Value result;
    for(auto e:cast<BundleType>(value.getType()).getElements())
      result=result?cat(result,f(value,e.name)):f(value,e.name);
    return result;
  }
  void unpack(Value dest,Value packed) {
    unsigned low=0;
    for(auto e:llvm::reverse(cast<BundleType>(dest.getType()).getElements())) {
      unsigned w=*cast<UIntType>(e.type).getWidth();c(f(dest,e.name),bits(packed,low+w-1,low));low+=w;
    }
  }
  // A depth-two Chisel Queue. Flow bypasses only while empty, without pipe.
  FModuleOp queue(unsigned width,bool flow) {
    auto key=std::make_pair(width,flow);auto it=queues.find(key);if(it!=queues.end())return it->second;
    auto saved=b.saveInsertionPoint();b.setInsertionPointToEnd(circuit.getBodyBlock());
    std::string name="GGHostXbar"+std::string(flow?"Flow":"Queue")+"2_"+std::to_string(width);
    auto type=token(u(width));
    auto q=b.create<FModuleOp>(loc,b.getStringAttr(name),ConventionAttr::get(b.getContext(),Convention::Internal),
      ArrayRef<PortInfo>{{b.getStringAttr("clock"),ClockType::get(b.getContext()),Direction::In},
        {b.getStringAttr("reset"),u(1),Direction::In},{b.getStringAttr("enq"),type,Direction::In},
        {b.getStringAttr("deq"),type,Direction::Out}});
    q->setAttr("goldengate.queueDepth",b.getI32IntegerAttr(2));
    q->setAttr("goldengate.queueFlow",b.getBoolAttr(flow));q->setAttr("goldengate.queuePipe",b.getBoolAttr(false));
    queues[key]=q;b.setInsertionPointToStart(q.getBodyBlock());auto oldTop=top;top=q;
    auto ep=reg(1,"enq_ptr"),dp=reg(1,"deq_ptr"),full=reg(1,"maybe_full");
    auto same=eq(ep,dp),empty=a(same,inv(full)),ready=inv(a(same,full));
    Value enq=q.getArgument(2),deq=q.getArgument(3),ev=f(enq,"valid"),dr=f(deq,"ready");
    Value valid=inv(empty);if(flow)valid=o(valid,ev);
    Value push=a(ready,ev),pop=a(valid,dr);
    if(flow) {push=a(push,inv(a(empty,dr)));pop=a(pop,inv(empty));}
    c(f(enq,"ready"),ready);c(f(deq,"valid"),valid);
    c(ep,mux(push,inv(ep),ep));c(dp,mux(pop,inv(dp),dp));
    c(full,mux(b.create<XorPrimOp>(loc,push,pop),push,full));
    SmallVector<Type> types{MemOp::getTypeForPort(2,u(width),MemOp::PortKind::Read),MemOp::getTypeForPort(2,u(width),MemOp::PortKind::Write)};
    SmallVector<Attribute> names{b.getStringAttr("read"),b.getStringAttr("write")};
    auto ram=b.create<MemOp>(loc,types,0,1,2,RUWAttr::Undefined,names,"ram");
    auto rd=ram.getResult(0),wr=ram.getResult(1);
    c(f(rd,"clk"),q.getArgument(0));c(f(rd,"en"),k(1,1));c(f(rd,"addr"),dp);
    c(f(wr,"clk"),q.getArgument(0));c(f(wr,"en"),push);c(f(wr,"addr"),ep);c(f(wr,"mask"),k(1,1));c(f(wr,"data"),f(enq,"bits"));
    c(f(deq,"bits"),flow?mux(empty,f(enq,"bits"),f(rd,"data")):f(rd,"data"));
    top=oldTop;b.restoreInsertionPoint(saved);return q;
  }
  InstanceOp instantiateQueue(unsigned width,bool flow,StringRef name) {
    auto q=queue(width,flow);auto instance=b.create<InstanceOp>(loc,q,name);
    c(instance.getResult(0),top.getArgument(0));c(instance.getResult(1),top.getArgument(1));return instance;
  }
  void payloadCopy(Value dest,Value source) {
    for(auto e:cast<BundleType>(dest.getType()).getElements())
      c(f(dest,e.name),resize(f(source,e.name),*cast<UIntType>(e.type).getWidth()));
  }
  // UserYanker uses a non-flow Queue because the following AXI4Buffer
  // contributes a minimum response latency of one. Payload is never reset.
  FModuleOp creditQueue(unsigned echoWidth,unsigned depth) {
    auto key=std::make_pair(echoWidth,depth);
    if(auto it=creditQueues.find(key);it!=creditQueues.end())return it->second;
    auto saved=b.saveInsertionPoint();auto oldTop=top;
    b.setInsertionPointToEnd(circuit.getBodyBlock());
    std::string name="GGHostXbarCredits"+std::to_string(depth)+"_"+std::to_string(echoWidth);
    auto type=token(u(std::max(1u,echoWidth)));
    auto q=b.create<FModuleOp>(loc,b.getStringAttr(name),ConventionAttr::get(b.getContext(),Convention::Internal),
      ArrayRef<PortInfo>{{b.getStringAttr("clock"),ClockType::get(b.getContext()),Direction::In},
        {b.getStringAttr("reset"),u(1),Direction::In},{b.getStringAttr("enq"),type,Direction::In},
        {b.getStringAttr("deq"),type,Direction::Out}});
    creditQueues[key]=q;
    q->setAttr("goldengate.queueDepth",b.getI32IntegerAttr(depth));
    q->setAttr("goldengate.queueFlow",b.getBoolAttr(false));
    q->setAttr("goldengate.queuePipe",b.getBoolAttr(false));
    b.setInsertionPointToStart(q.getBodyBlock());top=q;
    unsigned pw=std::max(1u,unsigned(llvm::Log2_64_Ceil(depth)));
    Value ep=reg(pw,"enq_ptr"),dp=reg(pw,"deq_ptr"),full=reg(1,"maybe_full");
    Value same=eq(ep,dp),ready=inv(a(same,full)),valid=inv(a(same,inv(full)));
    auto enq=from(q.getArgument(2)),deq=from(q.getArgument(3));
    Value push=a(enq.valid,ready),pop=a(deq.ready,valid);
    auto increment=[&](Value ptr) -> Value {
      if(depth==1)return k(pw,0);
      return mux(eq(ptr,k(pw,depth-1)),k(pw,0),
          bits(b.create<AddPrimOp>(loc,ptr,k(pw,1)),pw-1));
    };
    c(enq.ready,ready);c(deq.valid,valid);
    c(ep,mux(push,increment(ep),ep));c(dp,mux(pop,increment(dp),dp));
    c(full,mux(b.create<XorPrimOp>(loc,push,pop),push,full));
    if(!echoWidth)c(deq.bits,k(1,0));
    else if(depth==1) {
      auto data=reg(echoWidth,"data",false);c(data,mux(push,enq.bits,data));c(deq.bits,data);
    } else {
      SmallVector<Type> types{MemOp::getTypeForPort(depth,u(echoWidth),MemOp::PortKind::Read),
                             MemOp::getTypeForPort(depth,u(echoWidth),MemOp::PortKind::Write)};
      SmallVector<Attribute> names{b.getStringAttr("read"),b.getStringAttr("write")};
      auto ram=b.create<MemOp>(loc,types,0,1,depth,RUWAttr::Undefined,names,"echo_ram");
      auto rd=ram.getResult(0),wr=ram.getResult(1);
      c(f(rd,"clk"),q.getArgument(0));c(f(rd,"en"),k(1,1));c(f(rd,"addr"),dp);
      c(f(wr,"clk"),q.getArgument(0));c(f(wr,"en"),push);c(f(wr,"addr"),ep);
      c(f(wr,"mask"),k(1,1));c(f(wr,"data"),enq.bits);c(deq.bits,f(rd,"data"));
    }
    top=oldTop;b.restoreInsertionPoint(saved);return q;
  }
  void buffer(Packet src,Packet dst,StringRef name) {
    auto type=cast<BundleType>(src.bits.getType());
    auto q=instantiateQueue(width(type),false,name);
    auto enq=from(q.getResult(2)),deq=from(q.getResult(3));
    c(enq.valid,src.valid);c(src.ready,enq.ready);c(enq.bits,pack(src.bits));
    c(dst.valid,deq.valid);c(deq.ready,dst.ready);unpack(dst.bits,deq.bits);
  }
  FModuleOp idReuse() {
    if(reuseModule)return reuseModule;
    auto selected=*options.idSpace;
    unsigned iw=std::max(1u,selected.idBits),echoWidth=idBits>selected.idBits?idBits-selected.idBits:0;
    unsigned domains=1u<<selected.idBits;
    SmallVector<unsigned> caps(domains,0);
    // AXI4IdIndexer sums finite maxFlight over every aliased original ID.
    // LoadMem has an unbounded source maxFlight, so its domain uses the cap.
    for(unsigned input=0;input<inputCount;++input)
      for(unsigned i=0;i<inputIDCounts[input];++i) {
        unsigned mapped=(inputStarts[input]+i)&(domains-1);
        caps[mapped]=input?std::min<uint64_t>(selected.maxFlight,uint64_t(caps[mapped])+inputFlights[input]):
                           selected.maxFlight;
      }
    auto saved=b.saveInsertionPoint();auto oldTop=top;
    b.setInsertionPointToEnd(circuit.getBodyBlock());
    auto wide=master(idBits,addressBits),indexed=master(iw,addressBits);
    reuseModule=b.create<FModuleOp>(loc,b.getStringAttr("GGHostXbarIDReuse"),
      ConventionAttr::get(b.getContext(),Convention::Internal),
      ArrayRef<PortInfo>{{b.getStringAttr("clock"),ClockType::get(b.getContext()),Direction::In},
        {b.getStringAttr("reset"),u(1),Direction::In},{b.getStringAttr("source"),wide,Direction::In},
        {b.getStringAttr("sink"),indexed,Direction::Out}});
    SmallVector<Attribute> depths;for(auto cap:caps)depths.push_back(b.getI32IntegerAttr(cap));
    reuseModule->setAttr("goldengate.hostIDReuseBits",b.getI32IntegerAttr(selected.idBits));
    reuseModule->setAttr("goldengate.hostIDReuseMaxFlight",b.getI32IntegerAttr(selected.maxFlight));
    reuseModule->setAttr("goldengate.hostIDReuseQueueDepths",b.getArrayAttr(depths));
    b.setInsertionPointToStart(reuseModule.getBodyBlock());top=reuseModule;
    const StringRef channels[]{"aw","w","b","ar","r"};
    SmallVector<Packet> before,indexedPackets;
    for(unsigned j=0;j<5;++j) {
      auto wp=cast<BundleType>(cast<BundleType>(wide.getElements()[j].type).getElements()[2].type);
      auto ip=cast<BundleType>(cast<BundleType>(indexed.getElements()[j].type).getElements()[2].type);
      before.push_back(temporary(wp,"before_"+channels[j].str()));
      indexedPackets.push_back(temporary(ip,"indexed_"+channels[j].str()));
      auto source=from(f(top.getArgument(2),channels[j])),sink=from(f(top.getArgument(3),channels[j]));
      bool response=j==2||j==4;
      buffer(response?before.back():source,response?source:before.back(),"before_"+channels[j].str()+"_buffer");
      buffer(response?sink:indexedPackets.back(),response?indexedPackets.back():sink,"after_"+channels[j].str()+"_buffer");
    }
    // W has no ID or echo fields, and remains independent of address credits.
    c(indexedPackets[1].valid,before[1].valid);c(before[1].ready,indexedPackets[1].ready);
    payloadCopy(indexedPackets[1].bits,before[1].bits);
    for(auto [request,response]:{std::pair<unsigned,unsigned>{3,4},{0,2}}) {
      auto req=before[request],outReq=indexedPackets[request],resp=indexedPackets[response],outResp=before[response];
      Value requestID=selected.idBits?resize(f(req.bits,"id"),iw):k(iw,0);
      Value responseID=f(resp.bits,"id"),admit=k(1,0),responseValid=k(1,0);
      Value echo=k(std::max(1u,echoWidth),0);
      for(unsigned domain=0;domain<domains;++domain) {
        Value ready=k(1,0),valid=k(1,0),head=k(std::max(1u,echoWidth),0);
        if(caps[domain]) {
          auto queue=creditQueue(echoWidth,caps[domain]);
          auto inst=b.create<InstanceOp>(loc,queue,channels[request].str()+"_id_"+std::to_string(domain));
          c(inst.getResult(0),top.getArgument(0));c(inst.getResult(1),top.getArgument(1));
          auto enq=from(inst.getResult(2)),deq=from(inst.getResult(3));
          c(enq.valid,a(a(req.valid,outReq.ready),eq(requestID,k(iw,domain))));
          Value pop=a(a(resp.valid,outResp.ready),eq(responseID,k(iw,domain)));
          if(response==4)pop=a(pop,f(resp.bits,"last"));
          c(deq.ready,pop);
          c(enq.bits,echoWidth?bits(f(req.bits,"id"),idBits-1,selected.idBits):k(1,0));
          ready=enq.ready;valid=deq.valid;head=deq.bits;
        }
        admit=o(admit,a(eq(requestID,k(iw,domain)),ready));
        // Chisel Vec1 ignores the redundant one-bit dynamic index.
        if(domain==0) {responseValid=valid;echo=head;}
        else {responseValid=mux(eq(responseID,k(iw,domain)),valid,responseValid);
              echo=mux(eq(responseID,k(iw,domain)),head,echo);}
      }
      c(req.ready,a(outReq.ready,admit));c(outReq.valid,a(req.valid,admit));
      for(auto e:cast<BundleType>(outReq.bits.getType()).getElements())
        c(f(outReq.bits,e.name),e.name=="id"?requestID:f(req.bits,e.name));
      c(outResp.valid,resp.valid);c(resp.ready,outResp.ready);
      for(auto e:cast<BundleType>(outResp.bits.getType()).getElements()) {
        Value value=f(resp.bits,e.name);
        if(e.name=="id")value=echoWidth?(selected.idBits?cat(echo,responseID):echo):resize(responseID,idBits);
        c(f(outResp.bits,e.name),value);
      }
      assertion(o(inv(resp.valid),responseValid),channels[response].str()+" ID reuse response without request");
    }
    top=oldTop;b.restoreInsertionPoint(saved);return reuseModule;
  }
  // The same irrevocable width-two round-robin arbiter used by AXI4Xbar.
  // Return muxState, which is also the AW source recorded by the output queue.
  Value arbitrate(Packet sink,ArrayRef<Packet> sources,StringRef name) {
    // Chisel Mux1H with one source forwards its payload unconditionally.
    if(sources.size()==1) {
      c(sink.valid,sources[0].valid);c(sources[0].ready,sink.ready);
      payloadCopy(sink.bits,sources[0].bits);return k(1,1);
    }
    if(sources.size()>2)return arbitrateWide(sink,sources,name);
    auto idle=reg(1,name.str()+"_idle",true,1),state=reg(2,name.str()+"_state");
    auto mask=reg(2,name.str()+"_mask",true,3);
    auto valids=cat(sources[1].valid,sources[0].valid),any=o(sources[0].valid,sources[1].valid);
    auto filter=cat(a(valids,inv(mask)),valids);
    auto spread=o(filter,cat(k(1,0),bits(filter,3,1)));
    auto unready=o(cat(k(1,0),bits(spread,3,1)),cat(mask,k(2,0)));
    auto readys=inv(a(bits(unready,3,2),bits(unready,1))),winner=a(readys,valids);
    c(mask,mux(a(idle,any),o(winner,cat(bits(winner,0),k(1,0))),mask));
    assertion(inv(a(bits(winner,0),bits(winner,1,1))),name.str()+" has multiple winners");
    assertion(o(inv(any),inv(eq(winner,k(2,0)))),name.str()+" has no winner");
    auto selected=mux(idle,winner,state);c(state,selected);
    auto allowed=mux(idle,readys,state);
    c(sink.valid,mux(idle,any,o(a(bits(state,0),sources[0].valid),a(bits(state,1,1),sources[1].valid))));
    c(idle,mux(a(sink.valid,sink.ready),k(1,1),mux(any,k(1,0),idle)));
    for(unsigned i=0;i<2;++i)c(sources[i].ready,a(sink.ready,bits(allowed,i,i)));
    selectPayload(sink.bits,sources,selected);
    return selected;
  }
  // AXI4Xbar has a response arbiter per input with one source per connected
  // output. F1 may connect three or four channels. Keep the exact TLArbiter
  // rightOR/leftOR policy, including its winner capture while the sink stalls.
  Value arbitrateWide(Packet sink,ArrayRef<Packet> sources,StringRef name) {
    unsigned n=sources.size();Value valids=sources[0].valid;
    for(unsigned i=1;i<n;++i)valids=cat(sources[i].valid,valids);
    auto any=inv(eq(valids,k(n,0)));
    auto idle=reg(1,name.str()+"_idle",true,1),state=reg(n,name.str()+"_state");
    Value mask;
    if(n<64)mask=reg(n,name.str()+"_mask",true,(uint64_t(1)<<n)-1);
    else {
      auto initial=b.create<ConstantOp>(loc,u(n),APInt::getAllOnes(n));
      mask=b.create<RegResetOp>(loc,u(n),top.getArgument(0),top.getArgument(1),initial,name.str()+"_mask").getResult();
    }
    Value spread=cat(a(valids,inv(mask)),valids);
    for(unsigned shift=1;shift<n;shift*=2)
      spread=o(spread,cat(k(shift,0),bits(spread,2*n-1,shift)));
    auto unready=o(cat(k(1,0),bits(spread,2*n-1,1)),cat(mask,k(n,0)));
    auto readys=inv(a(bits(unready,2*n-1,n),bits(unready,n-1))),winner=a(readys,valids);
    Value nextMask=winner;
    for(unsigned shift=1;shift<n;shift*=2)
      nextMask=o(nextMask,cat(bits(nextMask,n-shift-1),k(shift,0)));
    c(mask,mux(a(idle,any),nextMask,mask));
    auto selected=mux(idle,winner,state),allowed=mux(idle,readys,state);c(state,selected);
    Value held=k(1,0);
    for(unsigned i=0;i<n;++i) {
      held=o(held,a(bits(state,i,i),sources[i].valid));
      c(sources[i].ready,a(sink.ready,bits(allowed,i,i)));
      for(unsigned j=0;j<i;++j)
        assertion(inv(a(bits(winner,i,i),bits(winner,j,j))),name.str()+" has multiple winners");
    }
    assertion(o(inv(any),inv(eq(winner,k(n,0)))),name.str()+" has no winner");
    c(sink.valid,mux(idle,any,held));
    c(idle,mux(a(sink.valid,sink.ready),k(1,1),mux(any,k(1,0),idle)));
    selectPayload(sink.bits,sources,selected);return selected;
  }
  void selectPayload(Value dest,ArrayRef<Packet> sources,Value selected) {
    for(auto e:cast<BundleType>(dest.getType()).getElements()) {
      unsigned w=*cast<UIntType>(e.type).getWidth();Value value=k(w,0);
      for(auto [i,p]:llvm::enumerate(sources))
        value=o(value,mux(bits(selected,i,i),resize(f(p.bits,e.name),w),k(w,0)));
      c(f(dest,e.name),value);
    }
  }
  void assertion(Value predicate,StringRef message) {
    b.create<AssertOp>(loc,top.getArgument(0),predicate,inv(top.getArgument(1)),message,ValueRange{},"");
  }
  // AXI4Xbar tracks a separate destination and count for every allocated ID.
  Value track(Value id,Value tag,Value reqFire,Value respID,Value respFire,
              unsigned idCount,unsigned legalFlight,bool overflow,StringRef name) {
    unsigned flight=std::min(7u,legalFlight),countBits=llvm::Log2_64_Ceil(flight+1);
    Value allowed=k(1,0);
    for(unsigned i=0;i<idCount;++i) {
      auto suffix=name.str()+"_"+std::to_string(i);
      auto count=reg(countBits,suffix+"_count"),last=reg(llvm::Log2_64_Ceil(options.channels),suffix+"_last",false);
      unsigned iw=*cast<UIntType>(id.getType()).getWidth(),rw=*cast<UIntType>(respID.getType()).getWidth();
      Value request=idCount==1?reqFire:a(eq(id,k(iw,i)),reqFire);
      Value response=idCount==1?respFire:a(eq(respID,k(rw,i)),respFire);
      auto plus=b.create<AddPrimOp>(loc,count,request).getResult();
      auto next=b.create<SubPrimOp>(loc,plus,response).getResult();c(count,bits(next,countBits-1));
      c(last,mux(request,tag,last));
      Value match=flight==1?k(1,1):eq(last,tag);
      Value permit=o(eq(count,k(countBits,0)),match);
      if(overflow)permit=a(permit,inv(eq(count,k(countBits,flight))));
      // Vec1's dynamic index ignores the input's redundant one-bit index.
      allowed=o(allowed,idCount==1?permit:a(eq(id,k(iw,i)),permit));
      assertion(o(inv(response),inv(eq(count,k(countBits,0)))),suffix+" response without request");
      assertion(o(inv(request),inv(eq(count,k(countBits,flight)))),suffix+" exceeds ID flight bound");
    }
    return allowed;
  }
  FModuleOp build() {
    b.setInsertionPointToEnd(circuit.getBodyBlock());
    auto physicalType=master(options.channelIDBits,options.channelAddressBits),wideType=master(idBits,addressBits);
    SmallVector<PortInfo> pp{{b.getStringAttr("clock"),ClockType::get(b.getContext()),Direction::In},
      {b.getStringAttr("reset"),u(1),Direction::In}};
    for(unsigned i=0;i<inputCount;++i) {
      std::string name=i==0?"loadmem":options.targets.empty()?"target":"target_"+std::to_string(i-1);
      pp.push_back({b.getStringAttr(name),master(inputIDBits[i],addressBits),Direction::In});
    }
    unsigned memoryPort=pp.size();
    pp.push_back({b.getStringAttr("mem"),FVectorType::get(physicalType,options.channels),Direction::Out});
    top=b.create<FModuleOp>(loc,b.getStringAttr("GGHostMemoryCrossbar"),ConventionAttr::get(b.getContext(),Convention::Internal),pp);
    top->setAttr("goldengate.fasedMaxFlightPerID",b.getI32IntegerAttr(options.fasedMaxFlightPerID));
    top->setAttr("goldengate.hostMemoryChannels",b.getI32IntegerAttr(options.channels));
    if(!options.targets.empty()) {
      SmallVector<Attribute> ranges;
      for(unsigned i=0;i<inputCount;++i)ranges.push_back(b.getDictionaryAttr({
        b.getNamedAttr("start",b.getI32IntegerAttr(inputStarts[i])),
        b.getNamedAttr("size",b.getI32IntegerAttr(inputIDCounts[i])),
        b.getNamedAttr("maxFlightPerID",b.getI32IntegerAttr(inputFlights[i]))}));
      top->setAttr("goldengate.hostMemoryInputIDRanges",b.getArrayAttr(ranges));
    }
    b.setInsertionPointToStart(top.getBodyBlock());
    const StringRef channels[]{"aw","w","b","ar","r"};
    SmallVector<SmallVector<Packet>> inputs(inputCount,SmallVector<Packet>(5));
    for(unsigned i=0;i<inputCount;++i)for(unsigned j=0;j<5;++j)inputs[i][j]=from(f(top.getArgument(2+i),channels[j]));
    SmallVector<SmallVector<Packet>> outputs(options.channels);
    // Each physical output has independent default depth-two AW/W/B/AR/R buffers.
    for(unsigned out=0;out<options.channels;++out) {
      Value physical=b.create<SubindexOp>(loc,top.getArgument(memoryPort),out);
      if(options.idSpace) {
        auto helper=idReuse();
        auto inst=b.create<InstanceOp>(loc,helper,"id_reuse"+std::to_string(out));
        c(inst.getResult(0),top.getArgument(0));c(inst.getResult(1),top.getArgument(1));
        for(unsigned j=0;j<5;++j) {
          auto wp=cast<BundleType>(cast<BundleType>(wideType.getElements()[j].type).getElements()[2].type);
          auto core=temporary(wp,"channel"+std::to_string(out)+"_"+channels[j].str());
          outputs[out].push_back(core);
          auto input=from(f(inst.getResult(2),channels[j])),output=from(f(inst.getResult(3),channels[j]));
          auto external=from(f(physical,channels[j]));
          bool response=j==2||j==4;
          auto src=response?input:core,dst=response?core:input;
          c(dst.valid,src.valid);c(src.ready,dst.ready);payloadCopy(dst.bits,src.bits);
          src=response?external:output;dst=response?output:external;
          c(dst.valid,src.valid);c(src.ready,dst.ready);payloadCopy(dst.bits,src.bits);
        }
        continue;
      }
      for(unsigned j=0;j<5;++j) {
        auto widePayload=cast<BundleType>(cast<BundleType>(wideType.getElements()[j].type).getElements()[2].type);
        auto core=temporary(widePayload,"channel"+std::to_string(out)+"_"+channels[j].str());outputs[out].push_back(core);
        auto q=instantiateQueue(width(widePayload),false,"buffer"+std::to_string(out)+"_"+channels[j].str());
        auto enq=from(q.getResult(2)),deq=from(q.getResult(3)),external=from(f(physical,channels[j]));
        bool response=j==2||j==4;
        auto src=response?external:core,dst=response?core:external;
        c(enq.valid,src.valid);c(src.ready,enq.ready);
        // Packing needs the queue's (five-bit-ID, aggregate-address) payload.
        Value packed=wire(widePayload,"buffer_input");payloadCopy(packed,src.bits);c(enq.bits,pack(packed));
        c(dst.valid,deq.valid);c(deq.ready,dst.ready);
        Value unpacked=wire(widePayload,"buffer_output");unpack(unpacked,deq.bits);payloadCopy(dst.bits,unpacked);
      }
    }
    SmallVector<SmallVector<Value>> awSelect(inputCount),arSelect(inputCount);
    SmallVector<SmallVector<Packet>> wideInput(inputCount,SmallVector<Packet>(5));
    for(unsigned i=0;i<inputCount;++i) {
      awSelect[i].resize(options.channels);arSelect[i].resize(options.channels);
      for(unsigned j=0;j<5;++j) {
        auto payloadType=cast<BundleType>(cast<BundleType>(wideType.getElements()[j].type).getElements()[2].type);
        wideInput[i][j]=temporary(payloadType,"input"+std::to_string(i)+"_"+channels[j].str());
        if(j==2||j==4)continue;
        for(auto e:payloadType.getElements()) {
          Value value=resize(f(inputs[i][j].bits,e.name),*cast<UIntType>(e.type).getWidth());
          if(e.name=="id"&&inputStarts[i])value=o(value,k(idBits,inputStarts[i]));
          c(f(wideInput[i][j].bits,e.name),value);
        }
      }
      for(unsigned out=0;out<options.channels;++out) {
        unsigned tagBits=llvm::Log2_64_Ceil(options.channels);
        awSelect[i][out]=options.channels==1?k(1,1):eq(bits(f(inputs[i][0].bits,"addr"),addressBits-1,options.channelAddressBits),k(tagBits,out));
        arSelect[i][out]=options.channels==1?k(1,1):eq(bits(f(inputs[i][3].bits,"addr"),addressBits-1,options.channelAddressBits),k(tagBits,out));
      }
    }
    // R/B route by the disjoint master ID ranges, with independent arbiters.
    for(unsigned i=0;i<inputCount;++i)for(unsigned j:{2u,4u}) {
      SmallVector<Packet> sources;
      for(unsigned out=0;out<options.channels;++out) {
        auto src=outputs[out][j];auto id=f(src.bits,"id");Value selected=selectResponse(id,i);
        Packet filtered{a(src.valid,selected),wire(u(1),"response_ready"),src.bits};sources.push_back(filtered);
      }
      // Delay writing each physical response ready until both input grants exist.
      auto dest=wideInput[i][j];c(dest.ready,inputs[i][j].ready);
      arbitrate(dest,sources,"response"+std::to_string(i)+"_"+channels[j].str());
      c(inputs[i][j].valid,dest.valid);
      for(auto e:cast<BundleType>(inputs[i][j].bits.getType()).getElements())
        c(f(inputs[i][j].bits,e.name),e.name=="id"?trimID(f(dest.bits,e.name),i):resize(f(dest.bits,e.name),*cast<UIntType>(e.type).getWidth()));
      (j==4?responseGrantsR:responseGrantsB)[i]=sources;
    }
    for(unsigned out=0;out<options.channels;++out)for(unsigned j:{2u,4u}) {
      auto id=f(outputs[out][j].bits,"id");
      Value ready;
      for(unsigned i=0;i<inputCount;++i) {
        auto grant=a(selectResponse(id,i),(j==4?responseGrantsR:responseGrantsB)[i][out].ready);
        ready=ready?o(ready,grant):grant;
      }
      c(outputs[out][j].ready,ready);
    }
    SmallVector<InstanceOp> inputQueue(inputCount);
    SmallVector<Value> inputLatched(inputCount),allowAR(inputCount),allowAW(inputCount);
    for(unsigned i=0;i<inputCount;++i) {
      allowAR[i]=k(1,1);allowAW[i]=k(1,1);
      if(options.channels>1) {
        auto tag=[&](ArrayRef<Value> selected)->Value {
          if(options.channels==2)return selected[1];
          unsigned width=llvm::Log2_64_Ceil(options.channels);Value result=k(width,0);
          for(unsigned out=1;out<options.channels;++out)result=o(result,mux(selected[out],k(width,out),k(width,0)));
          return result;
        };
        auto responseB=wideInput[i][2],responseR=wideInput[i][4];
        auto rawID=[&](Packet p)->Value {return trimID(f(p.bits,"id"),i);};
        auto readFire=a(a(responseR.valid,responseR.ready),f(responseR.bits,"last"));
        auto writeFire=a(responseB.valid,responseB.ready);
        allowAR[i]=track(f(inputs[i][3].bits,"id"),tag(arSelect[i]),a(inputs[i][3].valid,inputs[i][3].ready),rawID(responseR),readFire,
          inputIDCounts[i],inputFlights[i],inputFlights[i]>7,"read"+std::to_string(i));
        allowAW[i]=track(f(inputs[i][0].bits,"id"),tag(awSelect[i]),a(inputs[i][0].valid,inputs[i][0].ready),rawID(responseB),writeFire,
          inputIDCounts[i],inputFlights[i],inputFlights[i]>7,"write"+std::to_string(i));
        inputQueue[i]=instantiateQueue(options.channels,true,"input_aw_dest"+std::to_string(i));
        inputLatched[i]=reg(1,"input_aw_latched"+std::to_string(i));
        auto enq=from(inputQueue[i].getResult(2));
        c(enq.valid,a(inputs[i][0].valid,inv(inputLatched[i])));
        Value destinations=awSelect[i][0];for(unsigned out=1;out<options.channels;++out)destinations=cat(awSelect[i][out],destinations);
        c(enq.bits,destinations);
        auto fire=a(inputs[i][0].valid,inputs[i][0].ready);
        c(inputLatched[i],mux(fire,k(1,0),o(inputLatched[i],a(enq.valid,enq.ready))));
      }
      c(wideInput[i][3].valid,a(inputs[i][3].valid,allowAR[i]));
      c(inputs[i][3].ready,a(wideInput[i][3].ready,allowAR[i]));
      Value admitted=options.channels==1?k(1,1):o(inputLatched[i],f(inputQueue[i].getResult(2),"ready"));
      c(wideInput[i][0].valid,a(inputs[i][0].valid,a(admitted,allowAW[i])));
      c(inputs[i][0].ready,a(wideInput[i][0].ready,a(admitted,allowAW[i])));
      Value hasDestination=options.channels==1?k(1,1):f(inputQueue[i].getResult(3),"valid");
      c(wideInput[i][1].valid,a(inputs[i][1].valid,hasDestination));
      c(inputs[i][1].ready,a(wideInput[i][1].ready,hasDestination));
      if(options.channels>1)c(f(inputQueue[i].getResult(3),"ready"),a(a(inputs[i][1].valid,f(inputs[i][1].bits,"last")),wideInput[i][1].ready));
    }
    SmallVector<SmallVector<SmallVector<Value>>> requestReadys(inputCount,SmallVector<SmallVector<Value>>(3));
    for(unsigned out=0;out<options.channels;++out) {
      auto q=instantiateQueue(inputCount,true,"output_aw_source"+std::to_string(out));auto qe=from(q.getResult(2)),qd=from(q.getResult(3));
      auto latched=reg(1,"output_aw_latched"+std::to_string(out));
      auto aw=outputs[out][0];Packet awSink{wire(u(1),"aw_pre_valid"),wire(u(1),"aw_pre_ready"),aw.bits};
      auto admitted=o(latched,qe.ready);c(aw.valid,a(awSink.valid,admitted));c(awSink.ready,a(aw.ready,admitted));
      SmallVector<Packet> awSources,arSources,wSources;
      for(unsigned i=0;i<inputCount;++i) {
        auto awIn=wideInput[i][0],arIn=wideInput[i][3],wIn=wideInput[i][1];
        awSources.push_back({a(awIn.valid,awSelect[i][out]),wire(u(1),"aw_source_ready"),awIn.bits});
        arSources.push_back({a(arIn.valid,arSelect[i][out]),wire(u(1),"ar_source_ready"),arIn.bits});
        Value route=options.channels==1?k(1,1):bits(f(inputQueue[i].getResult(3),"bits"),out,out);
        wSources.push_back({a(wIn.valid,route),wire(u(1),"w_source_ready"),wIn.bits});
        requestReadys[i][0].push_back(a(awSelect[i][out],awSources.back().ready));
        requestReadys[i][1].push_back(a(route,wSources.back().ready));
        requestReadys[i][2].push_back(a(arSelect[i][out],arSources.back().ready));
      }
      auto winner=arbitrate(awSink,awSources,"aw"+std::to_string(out));
      c(qe.valid,a(awSink.valid,inv(latched)));c(qe.bits,winner);
      c(latched,mux(a(aw.valid,aw.ready),k(1,0),o(latched,a(qe.valid,qe.ready))));
      arbitrate(outputs[out][3],arSources,"ar"+std::to_string(out));
      auto w=outputs[out][1];auto selected=qd.bits;
      Value wValid;
      for(unsigned i=0;i<inputCount;++i) {
        auto valid=a(bits(selected,i,i),wSources[i].valid);
        wValid=wValid?o(wValid,valid):valid;
      }
      c(w.valid,a(wValid,qd.valid));selectPayload(w.bits,wSources,selected);
      for(unsigned i=0;i<inputCount;++i)c(wSources[i].ready,a(a(w.ready,qd.valid),bits(selected,i,i)));
      c(qd.ready,a(a(wValid,f(w.bits,"last")),w.ready));
    }
    for(unsigned i=0;i<inputCount;++i)for(unsigned j=0;j<3;++j) {
      Value ready=k(1,0);for(auto r:requestReadys[i][j])ready=o(ready,r);
      c(wideInput[i][j==2?3:j].ready,ready);
    }
    return top;
  }
  Value trimID(Value id,unsigned input) {
    return inputIDCounts[input]==1?k(1,0):resize(id,inputIDBits[input]);
  }
  Value selectResponse(Value id,unsigned input) {
    unsigned low=llvm::Log2_32(inputIDCounts[input]);
    if(!low)return eq(id,k(idBits,inputStarts[input]));
    auto high=bits(id,idBits-1,low);
    if(idBits-low==1 && inputStarts[input]==0)return inv(high);
    return eq(high,k(idBits-low,inputStarts[input]>>low));
  }
};
} // namespace
LogicalResult goldengate::buildHostMemoryCrossbar(CircuitOp circuit,
    const HostMemoryCrossbarOptions &options,std::string &error) {
  if(options.channels<1||options.channels>4||options.channelAddressBits<12||
      options.channelAddressBits>60||options.channelIDBits<(options.idSpace?1u:5u)||options.channelIDBits>16||
      !options.fasedMaxFlightPerID||options.fasedMaxFlightPerID>65536) {
    error="host crossbar requires one through four channels, bounded address/ID widths and a positive FASED ID flight bound";return failure();
  }
  if(options.idSpace&&(options.idSpace->idBits>options.channelIDBits||
      !options.idSpace->maxFlight||options.idSpace->maxFlight>2147483647)) {
    error="host ID reuse requires indexed bits within the physical ID width and a positive signed32-bit flight cap";
    return failure();
  }
  uint64_t ids=1;
  for(auto target:options.targets) {
    if(target.idBits<1||target.idBits>16||!target.maxFlightPerID||target.maxFlightPerID>65536) {
      error="host crossbar targets require bounded complete ID spaces and positive flight limits";return failure();
    }
    ids+=uint64_t(1)<<target.idBits;
  }
  if(!options.idSpace&&!options.targets.empty() && llvm::Log2_64_Ceil(ids)>options.channelIDBits) {
    error="required host memory channel ID bits exceed the physical interface; host ID reuse is required";return failure();
  }
  for(auto m:circuit.getOps<FModuleLike>())
    if(m.getModuleName().starts_with("GGHostXbar")||m.getModuleName()=="GGHostMemoryCrossbar") {
      error="host crossbar module names already exist";return failure();
    }
  XbarBuilder(circuit,options).build();return success();
}
