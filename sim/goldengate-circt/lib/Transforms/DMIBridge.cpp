// See LICENSE for license details.
#include "goldengate/DMIBridge.h"
#include "mlir/IR/Builders.h"
using namespace mlir;
using namespace circt::firrtl;

namespace {
struct Hardware {
  OpBuilder &b; Location loc; MLIRContext *ctx;
  UIntType u(unsigned width) { return UIntType::get(ctx, width, false); }
  Value field(Value v, StringRef name) { return b.create<SubfieldOp>(loc, v, name); }
  Value constant(unsigned w, uint64_t value) { return b.create<ConstantOp>(loc,u(w),APInt(w,value)); }
  Value both(Value a, Value c) { return b.create<AndPrimOp>(loc,a,c); }
  Value mux(Value c,Value yes,Value no) { return b.create<MuxPrimOp>(loc,c,yes,no); }
  Value invert(Value v) { return b.create<NotPrimOp>(loc,v); }
  void connect(Value d,Value s) { b.create<StrictConnectOp>(loc,d,s); }
  BundleType token(FIRRTLBaseType payload) {
    return BundleType::get(ctx,{{b.getStringAttr("ready"),true,u(1)},
      {b.getStringAttr("valid"),false,u(1)},{b.getStringAttr("bits"),false,payload}});
  }
  Value slice(Value v,unsigned hi,unsigned lo) { return b.create<BitsPrimOp>(loc,v,hi,lo); }
};

// Same Queue(entries=16, flow=false, pipe=false) state and asynchronous read
// memory as Chisel. RAM itself is not reset; accepted pushes still write RAM
// during reset while the queue's pointers and maybe_full synchronously clear.
FModuleOp queue16(CircuitOp circuit,StringRef name,unsigned width,Hardware &h) {
  auto &b=h.b; b.setInsertionPointToEnd(circuit.getBodyBlock());
  SmallVector<PortInfo> ports{{b.getStringAttr("clock"),ClockType::get(h.ctx),Direction::In},
    {b.getStringAttr("reset"),h.u(1),Direction::In},
    {b.getStringAttr("enq"),h.token(h.u(width)),Direction::In},
    {b.getStringAttr("deq"),h.token(h.u(width)),Direction::Out}};
  auto module=b.create<FModuleOp>(h.loc,b.getStringAttr(name),ConventionAttr::get(h.ctx,Convention::Internal),ports);
  b.setInsertionPointToStart(module.getBodyBlock());
  auto arg=[&](unsigned i)->Value{return module.getArgument(i);};
  auto reg=[&](unsigned w,StringRef n)->Value{
    return b.create<RegResetOp>(h.loc,h.u(w),arg(0),arg(1),h.constant(w,0),n).getResult();
  };
  Value enq=reg(4,"enq_ptr_value"),deq=reg(4,"deq_ptr_value"),fullState=reg(1,"maybe_full");
  Value equal=b.create<EQPrimOp>(h.loc,enq,deq);
  Value ready=h.invert(h.both(equal,fullState)),valid=h.invert(h.both(equal,h.invert(fullState)));
  Value push=h.both(ready,h.field(arg(2),"valid")),pop=h.both(valid,h.field(arg(3),"ready"));
  h.connect(h.field(arg(2),"ready"),ready);h.connect(h.field(arg(3),"valid"),valid);
  auto next=[&](Value v){return h.slice(b.create<AddPrimOp>(h.loc,v,h.constant(4,1)),3,0);};
  h.connect(enq,h.mux(push,next(enq),enq));h.connect(deq,h.mux(pop,next(deq),deq));
  h.connect(fullState,h.mux(b.create<XorPrimOp>(h.loc,push,pop),push,fullState));
  SmallVector<Type> types{MemOp::getTypeForPort(16,h.u(width),MemOp::PortKind::Read),
    MemOp::getTypeForPort(16,h.u(width),MemOp::PortKind::Write)};
  SmallVector<Attribute> names{b.getStringAttr("read"),b.getStringAttr("write")};
  auto ram=b.create<MemOp>(h.loc,types,0,1,16,RUWAttr::Undefined,names,"ram");
  Value r=ram.getResult(0),w=ram.getResult(1);
  h.connect(h.field(r,"clk"),arg(0));h.connect(h.field(r,"en"),h.constant(1,1));
  h.connect(h.field(r,"addr"),deq);h.connect(h.field(arg(3),"bits"),h.field(r,"data"));
  h.connect(h.field(w,"clk"),arg(0));h.connect(h.field(w,"en"),push);
  h.connect(h.field(w,"addr"),enq);h.connect(h.field(w,"mask"),h.constant(1,1));
  h.connect(h.field(w,"data"),h.field(arg(2),"bits"));return module;
}
}

LogicalResult goldengate::materializeDMIBridge(CircuitOp circuit,
    DictionaryAttr key,StringRef name,FModuleOp &result,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  auto cls=key?key.getAs<StringAttr>("class"):StringAttr();
  auto width=key?key.getAs<IntegerAttr>("addrBits"):IntegerAttr();
  if(!cls || cls.getValue()!="firechip.bridgeinterfaces.DMIBridgeParams" ||
     !width || isa<BoolAttr>(width) || width.getValue().getBitWidth()>64 ||
     width.getInt()<0 || width.getInt()>32)
    return reject("DMI requires DMIBridgeParams with an address width in 0..32");
  auto region=key.get("memoryRegionNameOpt");
  if(region && !isa<UnitAttr>(region)) {
    auto text=dyn_cast<StringAttr>(region);
    if(!text || text.getValue().empty())return reject("DMI memory region must be None or a nonempty name");
  }
  if(name.empty())return reject("DMI needs a nonempty module name");
  std::string reqName=name.str()+"_RequestQueue16",respName=name.str()+"_ResponseQueue16";
  for(auto module:circuit.getOps<FModuleLike>())
    if(module.getModuleName()==name || module.getModuleName()==reqName || module.getModuleName()==respName)
      return reject("DMI widget or queue module already exists");
  unsigned addrBits=width.getInt();auto *ctx=circuit.getContext();OpBuilder b(ctx);
  Hardware h{b,circuit.getLoc(),ctx};
  auto bundle=[&](std::initializer_list<BundleType::BundleElement> fields){return BundleType::get(ctx,fields);};
  auto req=bundle({{b.getStringAttr("addr"),false,h.u(addrBits)},
    {b.getStringAttr("data"),false,h.u(32)},{b.getStringAttr("op"),false,h.u(2)}});
  auto resp=bundle({{b.getStringAttr("data"),false,h.u(32)},{b.getStringAttr("resp"),false,h.u(2)}});
  auto debug=bundle({{b.getStringAttr("req"),true,h.token(req)},{b.getStringAttr("resp"),false,h.token(resp)}});
  auto bits=bundle({{b.getStringAttr("debug"),false,debug},{b.getStringAttr("reset"),false,h.u(1)},
    {b.getStringAttr("clock"),false,ClockType::get(ctx)}});
  auto host=bundle({{b.getStringAttr("hBits"),false,bits},
    {b.getStringAttr("toHost"),false,bundle({{b.getStringAttr("hReady"),true,h.u(1)},{b.getStringAttr("hValid"),false,h.u(1)}})},
    {b.getStringAttr("fromHost"),false,bundle({{b.getStringAttr("hReady"),false,h.u(1)},{b.getStringAttr("hValid"),true,h.u(1)}})}});
  auto words=FVectorType::get(h.token(h.u(32)),12);
  auto mcr=bundle({{b.getStringAttr("read"),false,words},{b.getStringAttr("write"),true,words},
    {b.getStringAttr("wstrb"),true,h.u(4)}});
  auto inQueue=queue16(circuit,reqName,addrBits+34,h),outQueue=queue16(circuit,respName,34,h);
  SmallVector<PortInfo> ports{{b.getStringAttr("hostClock"),ClockType::get(ctx),Direction::In},
    {b.getStringAttr("hostReset"),h.u(1),Direction::In},{b.getStringAttr("hPort"),host,Direction::In},
    {b.getStringAttr("mcr"),mcr,Direction::Out}};
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto widget=b.create<FModuleOp>(h.loc,b.getStringAttr(name),ConventionAttr::get(ctx,Convention::Internal),ports);
  widget->setAttr("goldengate.bridgeConstructor",key);
  const StringRef names[]{"in_bits_addr","in_bits_data","in_bits_op","in_valid","in_ready",
    "out_bits_data","out_bits_resp","out_valid","out_ready","step_size","done","start"};
  const unsigned widths[]{addrBits,32,2,1,1,32,2,1,1,32,1,1};
  SmallVector<Attribute> registry;
  for(unsigned i=0;i<12;++i)registry.push_back(b.getDictionaryAttr({
    b.getNamedAttr("name",b.getStringAttr(names[i])),b.getNamedAttr("offset",b.getI32IntegerAttr(4*i)),
    b.getNamedAttr("readable",b.getBoolAttr(true)),b.getNamedAttr("writeable",b.getBoolAttr(true))}));
  widget->setAttr("goldengate.mmioRegisters",b.getArrayAttr(registry));
  b.setInsertionPointToStart(widget.getBodyBlock());
  auto arg=[&](unsigned i)->Value{return widget.getArgument(i);};
  auto in=b.create<InstanceOp>(h.loc,inQueue,"inBuf"),out=b.create<InstanceOp>(h.loc,outQueue,"outBuf");
  Value hb=h.field(arg(2),"hBits"),th=h.field(arg(2),"toHost"),fh=h.field(arg(2),"fromHost");
  Value d=h.field(hb,"debug"),r=h.field(d,"req"),s=h.field(d,"resp");
  Value inEnq=in.getResult(2),inDeq=in.getResult(3),outEnq=out.getResult(2),outDeq=out.getResult(3);
  Value tokens=b.create<RegResetOp>(h.loc,h.u(32),arg(0),arg(1),h.constant(32,0),"tokensToEnqueue").getResult();
  Value done=b.create<EQPrimOp>(h.loc,tokens,h.constant(32,0));
  Value fire=h.both(h.both(h.field(th,"hValid"),h.field(fh,"hReady")),h.invert(done));
  Value queueReset=b.create<OrPrimOp>(h.loc,arg(1),h.both(fire,h.field(hb,"reset")));
  for(auto q:{in,out}){h.connect(q.getResult(0),arg(0));h.connect(q.getResult(1),queueReset);}
  h.connect(h.field(th,"hReady"),fire);h.connect(h.field(fh,"hValid"),fire);
  h.connect(h.field(r,"valid"),h.field(inDeq,"valid"));
  Value rb=h.field(r,"bits"),packed=h.field(inDeq,"bits");
  h.connect(h.field(rb,"addr"),addrBits?h.slice(packed,addrBits+33,34):h.constant(0,0));
  h.connect(h.field(rb,"data"),h.slice(packed,33,2));h.connect(h.field(rb,"op"),h.slice(packed,1,0));
  h.connect(h.field(inDeq,"ready"),h.both(fire,h.field(r,"ready")));
  h.connect(h.field(s,"ready"),h.field(outEnq,"ready"));
  h.connect(h.field(outEnq,"valid"),h.both(fire,h.field(s,"valid")));
  Value sb=h.field(s,"bits");
  h.connect(h.field(outEnq,"bits"),b.create<CatPrimOp>(h.loc,h.field(sb,"data"),h.field(sb,"resp")));
  auto lane=[&](StringRef group,unsigned i){return b.create<SubindexOp>(h.loc,h.field(arg(3),group),i).getResult();};
  SmallVector<Value> regs;
  for(unsigned i=0;i<12;++i) {
    bool pulse=i==3||i==8||i==11;
    Value v=pulse?b.create<RegResetOp>(h.loc,h.u(widths[i]),arg(0),arg(1),h.constant(widths[i],0),names[i]).getResult()
      :b.create<RegOp>(h.loc,h.u(widths[i]),arg(0),names[i]).getResult();
    regs.push_back(v);
    Value sample=i==4?h.field(inEnq,"ready"):i==5?h.slice(h.field(outDeq,"bits"),33,2)
      :i==6?h.slice(h.field(outDeq,"bits"),1,0):i==7?h.field(outDeq,"valid"):i==10?done
      :pulse?h.constant(1,0):v;
    Value write=lane("write",i),read=lane("read",i);
    h.connect(v,h.mux(h.field(write,"valid"),widths[i]?h.slice(h.field(write,"bits"),widths[i]-1,0):h.constant(0,0),sample));
    h.connect(h.field(write,"ready"),h.constant(1,1));h.connect(h.field(read,"valid"),h.constant(1,1));
    h.connect(h.field(read,"bits"),b.create<PadPrimOp>(h.loc,v,32));
  }
  Value request=b.create<CatPrimOp>(h.loc,regs[0],regs[1]);
  h.connect(h.field(inEnq,"bits"),b.create<CatPrimOp>(h.loc,request,regs[2]));
  h.connect(h.field(inEnq,"valid"),regs[3]);h.connect(h.field(outDeq,"ready"),regs[8]);
  Value decrement=h.slice(b.create<SubPrimOp>(h.loc,tokens,h.constant(32,1)),31,0);
  h.connect(tokens,h.mux(regs[11],regs[9],h.mux(fire,decrement,tokens)));
  result=widget;return success();
}
