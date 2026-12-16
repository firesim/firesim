// See LICENSE for license details.
#pragma once
#include "goldengate/PeekPokeMultiPort.h"
#include "goldengate/FIRRTLModuleEquivalence.h"
#include "mlir/IR/BuiltinOps.h"

namespace goldengate::detail {
inline circt::firrtl::BundleType peekPokeMCR(mlir::MLIRContext *ctx, unsigned count) {
  using namespace circt::firrtl;
  mlir::OpBuilder b(ctx);
  auto words = FVectorType::get(peekPokeToken(ctx, UIntType::get(ctx,32)), count);
  return BundleType::get(ctx, {{b.getStringAttr("read"),false,words},
      {b.getStringAttr("write"),true,words}, {b.getStringAttr("wstrb"),true,UIntType::get(ctx,4)}});
}
// The original Queue(UInt(32),2), with neither flow nor pipe. Reset flushes
// pointers, while a pre-edge enqueue still writes the unreset RAM.
inline circt::firrtl::FModuleOp buildPeekPokeStepQueue(circt::firrtl::CircuitOp circuit) {
  using namespace mlir; using namespace circt::firrtl;
  auto *ctx=circuit.getContext();OpBuilder b(ctx);auto loc=circuit.getLoc();
  auto bit=UIntType::get(ctx,1),word=UIntType::get(ctx,32);auto token=peekPokeToken(ctx,word);
  SmallVector<PortInfo> ports{{b.getStringAttr("clock"),ClockType::get(ctx),Direction::In},
      {b.getStringAttr("reset"),bit,Direction::In}, {b.getStringAttr("enq"),token,Direction::In},
      {b.getStringAttr("deq"),token,Direction::Out}};
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto module=b.create<FModuleOp>(loc,b.getStringAttr("GGPeekPokeStepQueue"),ConventionAttr::get(ctx,Convention::Internal),ports);
  b.setInsertionPointToStart(module.getBodyBlock());
  auto arg=[&](unsigned i){return module.getArgument(i);};
  auto field=[&](Value v,StringRef n)->Value{return b.create<SubfieldOp>(loc,v,n);};
  auto connect=[&](Value d,Value s){b.create<StrictConnectOp>(loc,d,s);};
  Value zero=b.create<ConstantOp>(loc,bit,llvm::APInt(1,0)),one=b.create<ConstantOp>(loc,bit,llvm::APInt(1,1));
  auto reg=[&](StringRef name)->Value{return b.create<RegResetOp>(loc,bit,arg(0),arg(1),zero,name).getResult();};
  Value enq=reg("enq_ptr_value"),deq=reg("deq_ptr_value"),maybe=reg("maybe_full");
  Value equal=b.create<EQPrimOp>(loc,enq,deq);
  Value full=b.create<AndPrimOp>(loc,equal,maybe),empty=b.create<AndPrimOp>(loc,equal,b.create<NotPrimOp>(loc,maybe));
  Value ready=b.create<NotPrimOp>(loc,full),valid=b.create<NotPrimOp>(loc,empty);
  Value push=b.create<AndPrimOp>(loc,ready,field(arg(2),"valid")),pop=b.create<AndPrimOp>(loc,valid,field(arg(3),"ready"));
  connect(field(arg(2),"ready"),ready);connect(field(arg(3),"valid"),valid);
  connect(enq,b.create<MuxPrimOp>(loc,push,b.create<NotPrimOp>(loc,enq),enq));
  connect(deq,b.create<MuxPrimOp>(loc,pop,b.create<NotPrimOp>(loc,deq),deq));
  connect(maybe,b.create<MuxPrimOp>(loc,b.create<XorPrimOp>(loc,push,pop),push,maybe));
  SmallVector<Type> types{MemOp::getTypeForPort(2,word,MemOp::PortKind::Read),MemOp::getTypeForPort(2,word,MemOp::PortKind::Write)};
  SmallVector<Attribute> names{b.getStringAttr("read"),b.getStringAttr("write")};
  auto memory=b.create<MemOp>(loc,types,0,1,2,RUWAttr::Undefined,names,"ram");
  auto read=memory.getResult(0),write=memory.getResult(1);
  connect(field(read,"clk"),arg(0));connect(field(read,"en"),one);connect(field(read,"addr"),deq);
  connect(field(arg(3),"bits"),field(read,"data"));
  connect(field(write,"clk"),arg(0));connect(field(write,"en"),push);connect(field(write,"addr"),enq);
  connect(field(write,"mask"),one);connect(field(write,"data"),field(arg(2),"bits"));
  return module;
}
inline circt::firrtl::FModuleOp buildMultiPortPeekPokeBank(circt::firrtl::CircuitOp circuit,
    const PeekPokeLayout &layout,circt::firrtl::FModuleOp queue) {
  using namespace mlir;using namespace circt::firrtl;
  auto *ctx=circuit.getContext();OpBuilder b(ctx);auto loc=circuit.getLoc();
  auto uint=[&](unsigned width){return UIntType::get(ctx,width);};auto bit=uint(1);
  SmallVector<PortInfo> ports{{b.getStringAttr("clock"),ClockType::get(ctx),Direction::In},
      {b.getStringAttr("reset"),bit,Direction::In},
      {b.getStringAttr("control"),peekPokeControl(ctx,layout),Direction::In},
      {b.getStringAttr("mcr"),peekPokeMCR(ctx,layout.words),Direction::Out}};
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto bank=b.create<FModuleOp>(loc,b.getStringAttr("GGPeekPokeMMIOBank"),ConventionAttr::get(ctx,Convention::Internal),ports);
  bank->setAttr("goldengate.peekPokeMultiPort",b.getBoolAttr(true));
  SmallVector<std::string> names{"tCycle_0","tCycle_1","tCycle_latch","STEP","DONE"};
  SmallVector<bool> readable{true,true,false,false,true},writeable{false,false,true,true,true};
  for(auto &entry:layout.fields)for(unsigned i=0;i<entry.chunks;++i) {
    names.push_back(entry.name+"_"+std::to_string(i));readable.push_back(true);writeable.push_back(entry.input);
  }
  names.push_back("PRECISE_PEEKABLE");readable.push_back(true);writeable.push_back(true);
  SmallVector<Attribute> registers;
  for(unsigned i=0;i<layout.words;++i)registers.push_back(b.getDictionaryAttr({
    b.getNamedAttr("name",b.getStringAttr(names[i])),b.getNamedAttr("offset",b.getI32IntegerAttr(4*i)),
    b.getNamedAttr("readable",b.getBoolAttr(readable[i])),b.getNamedAttr("writeable",b.getBoolAttr(writeable[i]))}));
  bank->setAttr("goldengate.mmioRegisters",b.getArrayAttr(registers));
  b.setInsertionPointToStart(bank.getBodyBlock());
  auto arg=[&](unsigned i){return bank.getArgument(i);};
  auto field=[&](Value v,StringRef n)->Value{return b.create<SubfieldOp>(loc,v,n);};
  auto connect=[&](Value d,Value s){b.create<StrictConnectOp>(loc,d,s);};
  auto constant=[&](unsigned w,uint64_t n)->Value{return b.create<ConstantOp>(loc,uint(w),llvm::APInt(w,n));};
  auto mux=[&](Value s,Value y,Value n)->Value{return b.create<MuxPrimOp>(loc,s,y,n);};
  auto slot=[&](StringRef group,unsigned i)->Value{return b.create<SubindexOp>(loc,field(arg(3),group),i);};
  Value zero=constant(1,0),one=constant(1,1),zeroWord=constant(32,0);
  SmallVector<Value> reads(layout.words,zeroWord);
  Value snapshot=b.create<RegOp>(loc,uint(64),arg(0),"tCycle_tCycle_mmreg").getResult();
  Value latch=slot("write",2);
  Value trigger=b.create<AndPrimOp>(loc,field(latch,"valid"),b.create<BitsPrimOp>(loc,field(latch,"bits"),0,0));
  connect(snapshot,mux(trigger,field(arg(2),"tCycle"),snapshot));
  reads[0]=b.create<BitsPrimOp>(loc,snapshot,31,0);reads[1]=b.create<BitsPrimOp>(loc,snapshot,63,32);
  for(auto pair:{std::make_pair(4U,"done"),std::make_pair(layout.words-1,"precisePeekable")}) {
    StringRef name=pair.first==4?"DONE":"PRECISE_PEEKABLE";
    Value reg=b.create<RegResetOp>(loc,uint(32),arg(0),arg(1),zeroWord,name).getResult();
    Value wr=slot("write",pair.first),sample=b.create<PadPrimOp>(loc,field(arg(2),pair.second),32);
    connect(reg,mux(field(wr,"valid"),field(wr,"bits"),sample));reads[pair.first]=reg;
  }
  for(auto &entry:layout.fields) {
    Value control=field(field(arg(2),entry.input?"pokes":"peeks"),entry.name);
    SmallVector<Value> chunks;Value poke=zero;
    for(unsigned i=0;i<entry.chunks;++i) {
      unsigned width=std::min(32U,entry.width-32*i),word=entry.word+i;
      Value reg=b.create<RegOp>(loc,uint(width),arg(0),"target_"+entry.name+"_"+std::to_string(i)).getResult();
      Value enable,data;
      if(entry.input) {
        Value wr=slot("write",word);enable=field(wr,"valid");
        data=b.create<BitsPrimOp>(loc,field(wr,"bits"),width-1,0);
        poke=b.create<OrPrimOp>(loc,poke,enable);
      }else {
        enable=field(control,"fire");data=b.create<BitsPrimOp>(loc,field(control,"value"),32*i+width-1,32*i);
      }
      // These chunks are unreset, including output captures during host reset.
      connect(reg,mux(enable,data,reg));reads[word]=b.create<PadPrimOp>(loc,reg,32);chunks.push_back(reg);
    }
    if(entry.input) {
      Value joined=chunks.back();
      for(unsigned i=chunks.size()-1;i>0;--i)joined=b.create<CatPrimOp>(loc,joined,chunks[i-1]);
      if(entry.isSigned)joined=b.create<AsSIntPrimOp>(loc,joined);
      connect(field(control,"value"),joined);connect(field(control,"poke"),poke);
    }
  }
  auto step=b.create<InstanceOp>(loc,queue,"step_q");
  connect(step.getResult(0),arg(0));connect(step.getResult(1),arg(1));
  b.create<ConnectOp>(loc,step.getResult(2),slot("write",3));
  b.create<ConnectOp>(loc,field(arg(2),"step"),step.getResult(3));
  Value enabled=b.create<NotPrimOp>(loc,arg(1));
  for(unsigned i=0;i<layout.words;++i) {
    connect(field(slot("read",i),"bits"),reads[i]);connect(field(slot("read",i),"valid"),i==3?zero:one);
    if(i!=3)connect(field(slot("write",i),"ready"),one);
    if(!writeable[i]||!readable[i]) {
      Value forbidden=field(slot(!writeable[i]?"write":"read",i),!writeable[i]?"valid":"ready");
      b.create<AssertOp>(loc,arg(0),b.create<NotPrimOp>(loc,forbidden),enabled,
          !writeable[i]?"PeekPoke register is read only":"PeekPoke register is write only",ValueRange{},"");
    }
  }
  return bank;
}
// Definition checks authorize a layout, never a marker or catalog alone.
inline mlir::LogicalResult validateMultiPortPeekPoke(circt::firrtl::CircuitOp circuit,
    circt::firrtl::FModuleOp engine,circt::firrtl::FModuleOp bank,
    circt::firrtl::FModuleOp queue,PeekPokeLayout &layout,std::string &error) {
  using namespace mlir;using namespace circt::firrtl;
  if(!engine||failed(parsePeekPokeLayout(engine->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor"),layout,error)))return failure();
  auto *ctx=circuit.getContext();OpBuilder b(ctx);OwningOpRef<ModuleOp> root=ModuleOp::create(circuit.getLoc());
  b.setInsertionPointToStart(root->getBody());auto reference=b.create<CircuitOp>(circuit.getLoc(),b.getStringAttr("PeekPokeReferenceDefinition"));
  auto expected=buildMultiPortPeekPokeEngine(reference,layout);
  if(!haveEquivalentFIRRTLModuleDefinitions(engine,expected)) {error="PeekPoke engine differs from its complete source-derived definition";return failure();}
  if(bank||queue) {
    auto expectedQueue=buildPeekPokeStepQueue(reference);
    auto expectedBank=buildMultiPortPeekPokeBank(reference,layout,expectedQueue);
    if(!bank||!queue||!haveEquivalentFIRRTLModuleDefinitions(queue,expectedQueue)||
        !haveEquivalentFIRRTLModuleDefinitions(bank,expectedBank)) {
      error="PeekPoke bank or STEP queue differs from its complete source-derived definition";return failure();
    }
  }
  return success();
}
} // namespace goldengate::detail
