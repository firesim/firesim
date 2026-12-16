// See LICENSE for license details.
// FPGAManagedStreamEngine.elaborateToHostCPUStream, including the two source
// flush fixes: no zero-credit request, full FIFO-sized flush counters, and a
// latched AXI request whose address/length remain stable under backpressure.
#include "goldengate/FPGAManagedStream.h"
#include "llvm/Support/MathExtras.h"
#include "mlir/IR/Builders.h"
using namespace mlir;
using namespace circt::firrtl;

namespace {
struct Logic {
  OpBuilder b;
  Location loc;
  Logic(MLIRContext *context, Location loc) : b(context), loc(loc) {}
  UIntType u(unsigned w) { return UIntType::get(b.getContext(), w, false); }
  Value c(unsigned w, uint64_t n) { return b.create<ConstantOp>(loc,u(w),APInt(w,n)); }
  Value f(Value v, StringRef name) { return b.create<SubfieldOp>(loc,v,name); }
  void set(Value d, Value s) { b.create<StrictConnectOp>(loc,d,s); }
  Value fit(Value v, unsigned w) {
    unsigned n=*cast<UIntType>(v.getType()).getWidth();
    if(n>w)return b.create<BitsPrimOp>(loc,v,w-1,0);
    if(n<w)return b.create<PadPrimOp>(loc,v,w);
    return v;
  }
  Value mux(Value c, Value y, Value n) { return b.create<MuxPrimOp>(loc,c,y,n); }
  Value both(Value a, Value b) { return this->b.create<AndPrimOp>(loc,a,b); }
  Value either(Value a, Value b) { return this->b.create<OrPrimOp>(loc,a,b); }
  Value inv(Value v) { return b.create<NotPrimOp>(loc,v); }
  Value eq(Value a, Value c) { return b.create<EQPrimOp>(loc,a,c); }
  Value nz(Value v) { return inv(eq(v,c(*cast<UIntType>(v.getType()).getWidth(),0))); }
  Value add(Value a, Value c) { return b.create<AddPrimOp>(loc,a,c); }
  Value sub(Value a, Value c) { return b.create<SubPrimOp>(loc,a,c); }
  Value lt(Value a, Value c) { return b.create<LTPrimOp>(loc,a,c); }
  Value min(Value a, Value c) { return mux(lt(a,c),a,c); }
  Value shl(Value a,unsigned n) { return b.create<ShlPrimOp>(loc,a,n); }
  Value shr(Value a,unsigned n) { return b.create<ShrPrimOp>(loc,a,n); }
  Value reg(unsigned w,Value clock,Value reset,StringRef name,uint64_t initial=0) {
    return b.create<RegResetOp>(loc,u(w),clock,reset,c(w,initial),name).getResult();
  }
  BundleType token(unsigned w) {
    return BundleType::get(b.getContext(),{{b.getStringAttr("ready"),true,u(1)},
      {b.getStringAttr("valid"),false,u(1)},{b.getStringAttr("bits"),false,u(w)}});
  }
};

// Chisel Queue(flow=false, pipe=false). Synchronous outgoing queues retain an
// unreset read-address register; metadata queues use combinational reads.
FModuleOp fifo(CircuitOp circuit,StringRef name,unsigned depth,unsigned dataWidth,bool sync) {
  Logic l(circuit.getContext(),circuit.getLoc());auto &b=l.b;
  unsigned ptrWidth=std::max(1u,llvm::Log2_32_Ceil(depth));
  unsigned countWidth=llvm::Log2_32_Ceil(depth+1);
  SmallVector<PortInfo> ports{{b.getStringAttr("clock"),ClockType::get(circuit.getContext()),Direction::In},
    {b.getStringAttr("reset"),l.u(1),Direction::In},
    {b.getStringAttr("enq"),l.token(dataWidth),Direction::In},
    {b.getStringAttr("deq"),l.token(dataWidth),Direction::Out},
    {b.getStringAttr("count"),l.u(countWidth),Direction::Out}};
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto m=b.create<FModuleOp>(l.loc,b.getStringAttr(name),ConventionAttr::get(circuit.getContext(),Convention::Internal),ports);
  b.setInsertionPointToStart(m.getBodyBlock());auto args=m.getBodyBlock()->getArguments();
  Value fullState=l.reg(1,args[0],args[1],"maybe_full");
  if(depth==1) {
    Value data=b.create<RegOp>(l.loc,l.u(dataWidth),args[0],"ram").getResult();
    Value push=l.both(l.inv(fullState),l.f(args[2],"valid"));
    Value pop=l.both(fullState,l.f(args[3],"ready"));
    l.set(fullState,l.mux(b.create<XorPrimOp>(l.loc,push,pop),push,fullState));
    l.set(data,l.mux(push,l.f(args[2],"bits"),data));
    l.set(l.f(args[2],"ready"),l.inv(fullState));l.set(l.f(args[3],"valid"),fullState);
    l.set(l.f(args[3],"bits"),data);l.set(args[4],fullState);return m;
  }
  Value enq=l.reg(ptrWidth,args[0],args[1],"enq_ptr_value");
  Value deq=l.reg(ptrWidth,args[0],args[1],"deq_ptr_value");
  Value equal=l.eq(enq,deq),full=l.both(equal,fullState),empty=l.both(equal,l.inv(fullState));
  Value push=l.both(l.inv(full),l.f(args[2],"valid")),pop=l.both(l.inv(empty),l.f(args[3],"ready"));
  auto next=[&](Value v){return l.mux(l.eq(v,l.c(ptrWidth,depth-1)),l.c(ptrWidth,0),l.fit(l.add(v,l.c(ptrWidth,1)),ptrWidth));};
  l.set(enq,l.mux(push,next(enq),enq));l.set(deq,l.mux(pop,next(deq),deq));
  l.set(fullState,l.mux(b.create<XorPrimOp>(l.loc,push,pop),push,fullState));
  l.set(l.f(args[2],"ready"),l.inv(full));l.set(l.f(args[3],"valid"),l.inv(empty));
  SmallVector<Type> types{MemOp::getTypeForPort(depth,l.u(dataWidth),MemOp::PortKind::Read),
    MemOp::getTypeForPort(depth,l.u(dataWidth),MemOp::PortKind::Write)};
  SmallVector<Attribute> names{b.getStringAttr("read"),b.getStringAttr("write")};
  auto ram=b.create<MemOp>(l.loc,types,0,1,depth,RUWAttr::Undefined,names,"ram");
  Value reader=ram.getResult(0),writer=ram.getResult(1),address=deq;
  if(sync) {
    address=b.create<RegOp>(l.loc,l.u(ptrWidth),args[0],"ram_read_addr").getResult();
    l.set(address,l.mux(pop,next(deq),deq));
  }
  l.set(l.f(reader,"clk"),args[0]);l.set(l.f(reader,"en"),l.c(1,1));l.set(l.f(reader,"addr"),address);
  l.set(l.f(args[3],"bits"),l.f(reader,"data"));
  l.set(l.f(writer,"clk"),args[0]);l.set(l.f(writer,"en"),push);l.set(l.f(writer,"mask"),l.c(1,1));
  l.set(l.f(writer,"addr"),enq);l.set(l.f(writer,"data"),l.f(args[2],"bits"));
  Value diff=l.fit(l.sub(l.fit(enq,countWidth),l.fit(deq,countWidth)),countWidth);
  Value wrapped=l.fit(l.add(l.c(countWidth,depth),diff),countWidth);
  l.set(args[4],l.mux(equal,l.mux(fullState,l.c(countWidth,depth),l.c(countWidth,0)),l.mux(l.lt(enq,deq),wrapped,diff)));
  return m;
}
} // namespace

LogicalResult goldengate::materializeFPGAManagedStream(CircuitOp circuit,
    const FPGAManagedStreamParameters &p,FModuleOp &result,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  unsigned pageBeats=p.peerToPeer?1:64;
  if(p.moduleName.empty()||p.moduleName.find('\0')!=std::string::npos)
    return reject("FPGA-managed stream needs a nonempty module identity");
  // Scala Int arithmetic must retain a positive rounded ring size in bytes.
  if(p.bufferDepth<=pageBeats||p.bufferDepth>(1u<<24))
    return reject("FPGA-managed buffer depth must exceed one page and round to at most1GiB");
  std::string queueName=p.moduleName+"OutgoingQueue",metadataName=p.moduleName+"WriteMetadata";
  for(auto m:circuit.getOps<FModuleLike>())
    if(m.getName()==p.moduleName||m.getName()==queueName||m.getName()==metadataName)
      return reject("FPGA-managed stream module identity already exists");
  Logic l(circuit.getContext(),circuit.getLoc());auto &b=l.b;
  unsigned ringBits=llvm::Log2_32_Ceil(p.bufferDepth)+6,creditBits=ringBits+1;
  uint64_t ringBytes=uint64_t(1)<<ringBits;
  unsigned beatBits=llvm::Log2_32_Ceil(pageBeats+1),flushBits=llvm::Log2_32_Ceil(std::max(p.bufferDepth,2*pageBeats)+1);
  auto outgoing=fifo(circuit,queueName,2*pageBeats,512,true);
  auto metadata=fifo(circuit,metadataName,p.bufferDepth/pageBeats,beatBits+1,false);
  auto words=FVectorType::get(l.token(32),7);
  auto mcr=BundleType::get(circuit.getContext(),{{b.getStringAttr("read"),false,words},
    {b.getStringAttr("write"),true,words},{b.getStringAttr("wstrb"),true,l.u(4)}});
  SmallVector<PortInfo> ports{{b.getStringAttr("clock"),ClockType::get(circuit.getContext()),Direction::In},
    {b.getStringAttr("reset"),l.u(1),Direction::In},
    {b.getStringAttr("stream"),l.token(512),Direction::In},
    {b.getStringAttr("mcr"),mcr,Direction::Out}};
  auto port=[&](StringRef n,unsigned w,Direction d){ports.push_back({b.getStringAttr(n),l.u(w),d});};
  port("aw_ready",1,Direction::In);port("aw_valid",1,Direction::Out);port("aw_bits_id",1,Direction::Out);
  port("aw_bits_addr",64,Direction::Out);port("aw_bits_len",8,Direction::Out);port("aw_bits_size",3,Direction::Out);
  port("aw_bits_burst",2,Direction::Out);port("aw_bits_cache",4,Direction::Out);port("aw_bits_prot",3,Direction::Out);
  port("aw_bits_qos",4,Direction::Out);port("aw_bits_lock",1,Direction::Out);
  port("w_ready",1,Direction::In);port("w_valid",1,Direction::Out);port("w_bits_data",512,Direction::Out);
  port("w_bits_strb",64,Direction::Out);port("w_bits_last",1,Direction::Out);
  port("b_ready",1,Direction::Out);port("b_valid",1,Direction::In);
  port("b_bits_id",1,Direction::In);port("b_bits_resp",2,Direction::In);
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto module=b.create<FModuleOp>(l.loc,b.getStringAttr(p.moduleName),ConventionAttr::get(circuit.getContext(),Convention::Internal),ports);
  module->setAttr("goldengate.fpgaManagedBufferDepth",b.getI32IntegerAttr(p.bufferDepth));
  module->setAttr("goldengate.fpgaManagedPeerToPeer",b.getBoolAttr(p.peerToPeer));
  b.setInsertionPointToStart(module.getBodyBlock());auto a=module.getBodyBlock()->getArguments();
  auto q=b.create<InstanceOp>(l.loc,outgoing,"outgoingQueue"),meta=b.create<InstanceOp>(l.loc,metadata,"inflightBeatCounts");
  for(auto i:{q,meta}) { l.set(i.getResult(0),a[0]);l.set(i.getResult(1),a[1]); }
  b.create<ConnectOp>(l.loc,q.getResult(2),a[2]);
  auto reg=[&](unsigned w,StringRef n,uint64_t initial=0){return l.reg(w,a[0],a[1],n,initial);};
  Value high=b.create<RegOp>(l.loc,l.u(32),a[0],"toHostPhysAddrHigh").getResult();
  Value low=b.create<RegOp>(l.loc,l.u(32),a[0],"toHostPhysAddrLow").getResult();
  Value consumed=reg(creditBits,"bytesConsumedByCPU"),writeCredits=reg(creditBits,"writeCredits",ringBytes),readCredits=reg(creditBits,"readCredits");
  Value ptr=reg(ringBits,"writePtr"),doneInit=reg(1,"doneInit"),doFlush=reg(1,"doFlush"),inFlush=reg(1,"inFlush");
  Value issue=reg(flushBits,"flushBeatsToIssue"),ack=reg(flushBits,"flushBeatsToAck");
  Value state=reg(2,"state"),left=reg(beatBits,"beatsToSendMinus1");
  Value requestBeats=b.create<RegOp>(l.loc,l.u(beatBits),a[0],"requestBeats").getResult();
  Value requestAddress=b.create<RegOp>(l.loc,l.u(64),a[0],"requestAddress").getResult();
  Value idle=l.eq(state,l.c(2,0)),address=l.eq(state,l.c(2,1)),data=l.eq(state,l.c(2,2));
  Value boundary=p.peerToPeer?l.c(beatBits,1):l.sub(l.c(beatBits,64),b.create<BitsPrimOp>(l.loc,ptr,11,6));
  Value writeable=l.min(l.min(q.getResult(4),l.shr(writeCredits,6)),boundary);
  Value start=l.both(l.f(meta.getResult(2),"ready"),l.both(l.nz(writeable),l.either(l.nz(issue),l.eq(writeable,boundary))));
  Value capture=l.both(idle,start);
  l.set(requestBeats,l.mux(capture,l.fit(writeable,beatBits),requestBeats));
  l.set(requestAddress,l.mux(capture,l.fit(l.add(b.create<CatPrimOp>(l.loc,high,low),ptr),64),requestAddress));
  Value beginFlush=l.both(idle,l.both(doFlush,l.both(l.inv(inFlush),l.nz(q.getResult(4)))));
  Value awFire=l.both(address,a[4]),wValid=l.both(data,l.f(q.getResult(3),"valid")),wFire=l.both(wValid,a[15]);
  Value last=l.eq(left,l.c(beatBits,0)),bFire=a[21];
  auto metaData=l.f(meta.getResult(3),"bits");
  Value ackBeats=b.create<BitsPrimOp>(l.loc,metaData,beatBits-1,0),ackFlush=b.create<BitsPrimOp>(l.loc,metaData,beatBits,beatBits);
  Value remaining=l.mux(l.lt(ackBeats,ack),l.fit(l.sub(ack,ackBeats),flushBits),l.c(flushBits,0));
  Value retiringFlush=l.both(bFire,ackFlush);
  l.set(state,l.mux(l.both(idle,start),l.c(2,1),l.mux(awFire,l.c(2,2),l.mux(l.both(wFire,last),l.c(2,0),state))));
  l.set(ptr,l.mux(awFire,l.fit(l.add(ptr,l.shl(requestBeats,6)),ringBits),ptr));
  l.set(left,l.mux(awFire,l.fit(l.sub(requestBeats,l.c(1,1)),beatBits),l.mux(wFire,l.fit(l.sub(left,l.c(1,1)),beatBits),left)));
  l.set(issue,l.mux(awFire,l.mux(l.lt(issue,requestBeats),l.c(flushBits,0),l.fit(l.sub(issue,requestBeats),flushBits)),l.mux(beginFlush,l.fit(q.getResult(4),flushBits),issue)));
  l.set(ack,l.mux(retiringFlush,remaining,l.mux(beginFlush,l.fit(q.getResult(4),flushBits),ack)));
  l.set(inFlush,l.mux(retiringFlush,l.nz(remaining),l.mux(beginFlush,l.c(1,1),inFlush)));
  Value nextWrite=writeCredits,nextRead=readCredits;
  if(!p.peerToPeer) {
    nextWrite=l.mux(awFire,l.fit(l.sub(l.add(writeCredits,consumed),l.shl(requestBeats,6)),creditBits),l.fit(l.add(writeCredits,consumed),creditBits));
    nextRead=l.mux(bFire,l.fit(l.sub(l.add(readCredits,l.shl(ackBeats,6)),consumed),creditBits),l.fit(l.sub(readCredits,consumed),creditBits));
  }
  l.set(writeCredits,nextWrite);l.set(readCredits,nextRead);
  l.set(l.f(meta.getResult(2),"valid"),awFire);
  l.set(l.f(meta.getResult(2),"bits"),b.create<CatPrimOp>(l.loc,l.nz(issue),requestBeats));
  l.set(l.f(meta.getResult(3),"ready"),bFire);
  l.set(a[5],address);l.set(a[6],l.c(1,0));
  l.set(a[7],requestAddress);
  l.set(a[8],l.fit(l.sub(requestBeats,l.c(1,1)),8));
  l.set(a[9],l.c(3,6));l.set(a[10],l.c(2,1));l.set(a[11],l.c(4,2));
  l.set(a[12],l.c(3,0));l.set(a[13],l.c(4,0));l.set(a[14],l.c(1,0));
  l.set(a[16],wValid);l.set(a[17],l.f(q.getResult(3),"bits"));l.set(a[18],l.c(64,~uint64_t(0)));l.set(a[19],last);
  l.set(l.f(q.getResult(3),"ready"),l.both(data,a[15]));l.set(a[20],l.c(1,1));
  SmallVector<Value> values{high,low,readCredits,consumed,doneInit,doFlush,l.inv(l.either(doFlush,inFlush))};
  const char *registerNames[]{"toHostPhysAddrHigh","toHostPhysAddrLow","bytesAvailable","bytesConsumed","toHostStreamDoneInit","toHostStreamFlush","toHostStreamFlushDone"};
  SmallVector<Attribute> registers;
  for(unsigned i=0;i<7;i++) {
    bool writable=i!=2&&i!=6;
    Value rd=b.create<SubindexOp>(l.loc,l.f(a[3],"read"),i),wr=b.create<SubindexOp>(l.loc,l.f(a[3],"write"),i);
    l.set(l.f(rd,"valid"),l.c(1,1));l.set(l.f(rd,"bits"),l.fit(values[i],32));l.set(l.f(wr,"ready"),l.c(1,1));
    if(!writable)
      b.create<AssertOp>(l.loc,a[0],l.inv(l.f(wr,"valid")),l.inv(a[1]),
          "FPGA-managed stream register is read only",ValueRange{},"");
    if(writable) {
      Value value=values[i],hold=value;
      unsigned width=*cast<UIntType>(value.getType()).getWidth();
      if(i==3&&!p.peerToPeer)hold=l.c(width,0);
      if(i==5)hold=l.mux(idle,l.c(1,0),doFlush);
      l.set(value,l.mux(l.f(wr,"valid"),l.fit(l.f(wr,"bits"),width),hold));
    }
    registers.push_back(b.getDictionaryAttr({b.getNamedAttr("name",b.getStringAttr(registerNames[i])),b.getNamedAttr("offset",b.getI32IntegerAttr(i*4)),b.getNamedAttr("readable",b.getBoolAttr(true)),b.getNamedAttr("writeable",b.getBoolAttr(writable))}));
  }
  module->setAttr("goldengate.mmioRegisters",b.getArrayAttr(registers));
  auto assertion=[&](Value predicate,StringRef message){b.create<AssertOp>(l.loc,a[0],predicate,l.inv(a[1]),message,ValueRange{},"");};
  assertion(b.create<GEQPrimOp>(l.loc,readCredits,consumed),"Driver read more bytes than available in circular buffer.");
  assertion(b.create<LEQPrimOp>(l.loc,l.fit(l.add(writeCredits,consumed),creditBits),l.c(creditBits,ringBytes)),"Driver granted more write credit than physically allowable.");
  assertion(l.either(l.inv(a[21]),l.f(meta.getResult(3),"valid")),"FPGA-managed stream response without outstanding metadata");
  Value previous=b.create<RegOp>(l.loc,l.u(creditBits),a[0],"previousBytesConsumed").getResult();l.set(previous,consumed);
  assertion(l.either(l.inv(doneInit),l.either(l.inv(l.nz(previous)),l.inv(l.nz(consumed)))),"Back-to-back MMIO accesses, or incorrect toggling on bytesConsumedByCPU");
  assertion(l.both(l.nz(boundary),b.create<LEQPrimOp>(l.loc,boundary,l.c(beatBits, pageBeats))),"FPGA-managed stream page boundary invalid");
  result=module;return success();
}
