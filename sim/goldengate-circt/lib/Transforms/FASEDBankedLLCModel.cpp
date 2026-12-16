// See LICENSE for license details.
// Source: LastLevelCache.scala BankedLLCModel at FireSim9db588176c19.
#include "goldengate/FASEDLLCModel.h"
#include "goldengate/FASEDGeometry.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/OwningOpRef.h"
#include "mlir/IR/Verifier.h"
#include "mlir/IR/SymbolTable.h"
#include "llvm/Support/MathExtras.h"
#include <map>

using namespace mlir;
using namespace circt::firrtl;
namespace {
struct Packet {
  Value valid, ready;
  SmallVector<Value> fields;
};
struct Arbitration {
  Value valid, chosen;
  SmallVector<Value> fields, ready;
};
struct BankedBuilder {
  CircuitOp circuit;
  unsigned banks, sets, bankBits;
  goldengate::FASEDGeometry geometry;
  OpBuilder b;
  Location loc;
  FModuleOp top;
  SmallVector<FModuleOp> definitions;
  SmallVector<InstanceOp> instances;
  std::map<std::string,unsigned> ports;
  BankedBuilder(CircuitOp c,unsigned banks,unsigned sets,
                goldengate::FASEDGeometry g)
      :circuit(c),banks(banks),sets(sets),bankBits(llvm::Log2_32(banks)),
       geometry(g),b(c.getContext()),loc(c.getLoc()){}
  UIntType u(unsigned width){return UIntType::get(b.getContext(),width);}
  Value k(unsigned width,uint64_t value){return b.create<ConstantOp>(loc,u(width),APInt(width,value));}
  Value arg(StringRef name){return top.getArgument(ports.at(name.str()));}
  Value pin(unsigned bank,StringRef name){return instances[bank].getResult(ports.at(name.str()));}
  Value land(Value x,Value y){return b.create<AndPrimOp>(loc,x,y);}
  Value lor(Value x,Value y){return b.create<OrPrimOp>(loc,x,y);}
  Value inv(Value x){return b.create<NotPrimOp>(loc,x);}
  Value eq(Value x,Value y){return b.create<EQPrimOp>(loc,x,y);}
  Value mux(Value cond,Value yes,Value no){return b.create<MuxPrimOp>(loc,cond,yes,no);}
  Value bits(Value x,unsigned hi,unsigned lo=0){return b.create<BitsPrimOp>(loc,x,hi,lo);}
  Value resize(Value x,unsigned width){
    unsigned old=*cast<UIntType>(x.getType()).getWidth();
    if(old>width)return bits(x,width-1);
    if(old<width)return b.create<PadPrimOp>(loc,x,width);
    return x;
  }
  void con(Value dest,Value source){b.create<StrictConnectOp>(loc,dest,source);}
  Value wire(StringRef name,unsigned width){return b.create<WireOp>(loc,u(width),name).getResult();}
  Value reg(StringRef name,unsigned width,bool reset=true){
    if(!reset)return b.create<RegOp>(loc,u(width),arg("clock"),name).getResult();
    return b.create<RegResetOp>(loc,u(width),arg("clock"),
        land(arg("reset"),arg("targetFire")),k(width,0),name).getResult();
  }
  void update(Value state,Value value){con(state,mux(arg("targetFire"),value,state));}
  // Original Queue defaults: non-flow, non-pipe, unreset payload, synchronous
  // pointer/full reset. Even an accepted reset-edge enqueue writes payload.
  Packet queue(StringRef prefix,unsigned depth,Value valid,ArrayRef<Value> fields,Value ready){
    unsigned pw=std::max(1u,unsigned(llvm::Log2_32_Ceil(depth)));
    Value enq=reg((prefix+"_enq").str(),pw),deq=reg((prefix+"_deq").str(),pw),
          fullFlag=reg((prefix+"_full").str(),1);
    Value equal=eq(enq,deq),canEnq=inv(land(equal,fullFlag)),canDeq=inv(land(equal,inv(fullFlag)));
    Value push=land(valid,canEnq),pop=land(canDeq,ready);
    auto increment=[&](Value ptr){
      return depth==1?k(pw,0):bits(b.create<AddPrimOp>(loc,ptr,k(pw,1)),pw-1);
    };
    update(enq,mux(push,increment(enq),enq));update(deq,mux(pop,increment(deq),deq));
    update(fullFlag,mux(b.create<XorPrimOp>(loc,push,pop),push,fullFlag));
    SmallVector<Value> head;
    for(auto [field,value]:llvm::enumerate(fields)){
      unsigned width=*cast<UIntType>(value.getType()).getWidth();Value selected;
      for(unsigned i=0;i<depth;++i){
        auto slot=reg((prefix+"_data"+Twine(field)+"_"+Twine(i)).str(),width,false);
        update(slot,mux(land(push,eq(enq,k(pw,i))),value,slot));
        selected=i?mux(eq(deq,k(pw,i)),slot,selected):slot;
      }
      head.push_back(selected);
    }
    return {canDeq,canEnq,std::move(head)};
  }
  // Chisel RRArbiter's unreset lastGrant and prefix-permission ready signals.
  // It deliberately defaults chosen to the final input if none are valid.
  Arbitration arbitrate(StringRef prefix,ArrayRef<Packet> inputs,Value ready){
    unsigned iw=std::max(1u,bankBits);Value last=reg((prefix+"_lastGrant").str(),iw,false);
    SmallVector<Value> mask,maskedPrefix{k(1,0)},validPrefix{k(1,0)};
    for(unsigned i=0;i<banks;++i){
      mask.push_back(b.create<GTPrimOp>(loc,k(iw,i),last));
      maskedPrefix.push_back(lor(maskedPrefix.back(),land(inputs[i].valid,mask.back())));
      validPrefix.push_back(lor(validPrefix.back(),inputs[i].valid));
    }
    Value chosen=k(iw,banks-1);
    for(int i=int(banks)-2;i>=0;--i)chosen=mux(inputs[i].valid,k(iw,i),chosen);
    for(int i=int(banks)-1;i>=1;--i)chosen=mux(land(inputs[i].valid,mask[i]),k(iw,i),chosen);
    auto select=[&](auto get){
      Value value=get(inputs[0]);
      for(unsigned i=1;i<banks;++i)value=mux(eq(chosen,k(iw,i)),get(inputs[i]),value);
      return value;
    };
    Arbitration out;out.chosen=chosen;out.valid=select([](const Packet &p){return p.valid;});
    for(unsigned field=0;field<inputs[0].fields.size();++field)
      out.fields.push_back(select([&](const Packet &p){return p.fields[field];}));
    for(unsigned i=0;i<banks;++i)
      out.ready.push_back(land(ready,lor(land(inv(maskedPrefix[i]),mask[i]),
          land(inv(maskedPrefix.back()),inv(validPrefix[i])))));
    update(last,mux(land(ready,out.valid),chosen,last));return out;
  }
  Value selectBank(Value address){return bits(b.create<DShrPrimOp>(loc,address,arg("blockBits")),bankBits-1);}
  Value encode(unsigned bank,Value id){return resize(b.create<CatPrimOp>(loc,k(bankBits,bank),bits(id,2)),geometry.idBits);}
  Value responseBank(Value id){return bits(id,geometry.idBits-1,3);}
  LogicalResult build(std::string &error){
    for(unsigned i=0;i<banks;++i){
      auto root=ModuleOp::create(loc);OwningOpRef<ModuleOp> owned(root);
      OpBuilder temp(b.getContext());temp.setInsertionPointToStart(root.getBody());
      auto scope=temp.create<CircuitOp>(loc,b.getStringAttr("GGFASEDLLCModel"));
      scope->setAttrs(circuit->getAttrs());scope.setName("GGFASEDLLCModel");
      // Legacy materializers prefer the selected live engine's constructor.
      // Raw annotations can describe other models with different ID/address
      // widths. Carry the real selection through this private construction.
      FModuleOp context;
      for(auto module:circuit.getOps<FModuleOp>())if(module.getName()=="GGFASEDTokenEngine") {
        temp.setInsertionPointToEnd(scope.getBodyBlock());
        context=cast<FModuleOp>(module->clone());temp.insert(context.getOperation());
      }
      FModuleOp bank;
      if(failed(goldengate::materializeFASEDLLCBank(scope,{sets,bankBits,i},bank,error)))return failure();
      if(context)context.erase();
      std::map<std::string,std::string> names;
      for(auto module:scope.getOps<FModuleLike>())names[module.getModuleName().str()]=module.getModuleName().str()+"_Bank"+std::to_string(i);
      scope.walk([&](InstanceOp instance){
        auto found=names.find(instance.getModuleName().str());
        if(found!=names.end())instance.setModuleNameAttr(FlatSymbolRefAttr::get(b.getContext(),found->second));
      });
      for(auto module:scope.getOps<FModuleLike>())
        SymbolTable::setSymbolName(module,names.at(module.getModuleName().str()));
      definitions.push_back(bank);
      for(auto module:llvm::make_early_inc_range(scope.getOps<FModuleLike>()))
        module->moveBefore(circuit.getBodyBlock(),circuit.getBodyBlock()->end());
    }
    SmallVector<PortInfo> interface;
    unsigned publicPorts=0;
    for(auto p:definitions[0].getPorts()){
      if(p.name=="state")break;
      ports[p.name.str()]=interface.size();interface.push_back(p);++publicPorts;
    }
    // Keep each bank's diagnostics independent; the four public source
    // instrumentation counters below retain the original aggregation policy.
    for(unsigned i=0;i<banks;++i)for(unsigned p=publicPorts;p<definitions[i].getNumPorts();++p){
      auto info=definitions[i].getPorts()[p];info.name=b.getStringAttr("bank_"+std::to_string(i)+"_"+info.name.str());interface.push_back(info);
    }
    b.setInsertionPointToEnd(circuit.getBodyBlock());
    top=b.create<FModuleOp>(loc,b.getStringAttr("GGFASEDLLCModel"),ConventionAttr::get(b.getContext(),Convention::Internal),interface);
    b.setInsertionPointToStart(top.getBodyBlock());
    for(unsigned i=0;i<banks;++i)instances.push_back(b.create<InstanceOp>(loc,definitions[i],"llc_bank_"+std::to_string(i)));
    for(unsigned i=0;i<banks;++i){
      for(StringRef name:{"clock","reset","targetFire","wayBits","setBits","blockBits","activeMSHRs"})con(pin(i,name),arg(name));
      unsigned offset=publicPorts+i*(definitions[i].getNumPorts()-publicPorts);
      for(unsigned p=publicPorts;p<definitions[i].getNumPorts();++p)con(top.getArgument(offset+p-publicPorts),instances[i].getResult(p));
    }
    Value readBank=selectBank(arg("arAddr")),writeBank=selectBank(arg("awAddr"));
    Value awReady=wire("targetAWReady",1),wPop=wire("targetWPop",1);
    Value memAWValid=wire("memoryAWValid",1),memChosen=wire("memoryAWChosen",bankBits),memWPop=wire("memoryWPop",1);
    SmallVector<Value> targetBankBits{writeBank},memoryBankBits{memChosen};
    auto writes=queue("targetWBank",2*banks,land(arg("awValid"),awReady),targetBankBits,wPop);
    auto memoryWrites=queue("memoryWBank",2*banks,land(memAWValid,arg("memAwReady")),memoryBankBits,memWPop);
    Value arReady=k(1,0),awBankReady=k(1,0),wReady=k(1,0);
    for(unsigned i=0;i<banks;++i){
      Value read=eq(readBank,k(bankBits,i)),write=eq(writeBank,k(bankBits,i)),data=eq(writes.fields[0],k(bankBits,i));
      con(pin(i,"arValid"),land(arg("arValid"),read));con(pin(i,"awValid"),land(land(arg("awValid"),write),writes.ready));
      for(StringRef channel:{"ar","aw"})for(StringRef field:{"Id","Len","Addr"})
        con(pin(i,(channel+field).str()),arg((channel+field).str()));
      con(pin(i,"wValid"),land(land(arg("wValid"),writes.valid),data));con(pin(i,"wLast"),arg("wLast"));
      arReady=lor(arReady,land(pin(i,"arReady"),read));awBankReady=lor(awBankReady,land(pin(i,"awReady"),write));
      wReady=lor(wReady,land(pin(i,"wReady"),data));
    }
    con(arg("arReady"),arReady);con(awReady,land(writes.ready,awBankReady));con(arg("awReady"),awReady);
    Value wAccept=land(writes.valid,wReady);con(arg("wReady"),wAccept);con(wPop,land(land(arg("wValid"),wAccept),arg("wLast")));
    for(StringRef channel:{"rResp","wResp"}){
      SmallVector<Packet> responses;SmallVector<Value> dequeue;
      for(unsigned i=0;i<banks;++i){
        auto ready=wire((channel+"_ready"+Twine(i)).str(),1);dequeue.push_back(ready);
        SmallVector<Value> fields{pin(i,(channel+"Id").str())};if(channel=="rResp")fields.push_back(pin(i,"rRespLen"));
        auto q=queue((channel+"_queue"+Twine(i)).str(),1,pin(i,(channel+"Valid").str()),fields,ready);
        con(pin(i,(channel+"Ready").str()),q.ready);responses.push_back(q);
      }
      auto out=arbitrate(channel,responses,arg((channel+"Ready").str()));
      con(arg((channel+"Valid").str()),out.valid);con(arg((channel+"Id").str()),out.fields[0]);
      if(channel=="rResp")con(arg("rRespLen"),out.fields[1]);
      for(unsigned i=0;i<banks;++i)con(dequeue[i],out.ready[i]);
    }
    for(StringRef channel:{"memAr","memAw"}){
      bool write=channel=="memAw";SmallVector<Packet> inputs;
      for(unsigned i=0;i<banks;++i)inputs.push_back({pin(i,(channel+"Valid").str()),{},
        {encode(i,pin(i,(channel+"Id").str())),pin(i,(channel+"Len").str()),pin(i,(channel+"Addr").str())}});
      Value ready=write?land(arg("memAwReady"),memoryWrites.ready):arg("memArReady");
      auto out=arbitrate(channel,inputs,ready);
      Value valid=write?land(out.valid,memoryWrites.ready):out.valid;
      con(arg((channel+"Valid").str()),valid);
      unsigned field=0;for(StringRef name:{"Id","Len","Addr"})con(arg((channel+name).str()),out.fields[field++]);
      for(unsigned i=0;i<banks;++i)con(pin(i,(channel+"Ready").str()),out.ready[i]);
      if(write){con(memChosen,out.chosen);con(memAWValid,valid);}
    }
    Value memWValid=k(1,0),memWLast=k(1,0);
    for(unsigned i=0;i<banks;++i){
      auto selected=eq(memoryWrites.fields[0],k(bankBits,i));
      memWValid=lor(memWValid,land(selected,pin(i,"memWValid")));memWLast=lor(memWLast,land(selected,pin(i,"memWLast")));
      con(pin(i,"memWReady"),land(land(arg("memWReady"),memoryWrites.valid),selected));
    }
    con(arg("memWValid"),land(memoryWrites.valid,memWValid));con(arg("memWLast"),memWLast);
    con(memWPop,land(land(land(arg("memWReady"),memoryWrites.valid),memWValid),memWLast));
    Value readResponseReady=k(1,0),writeResponseReady=k(1,0);
    for(unsigned i=0;i<banks;++i){
      Value read=eq(responseBank(arg("memRId")),k(geometry.idBits-3,i)),write=eq(responseBank(arg("memBId")),k(geometry.idBits-3,i));
      SmallVector<Value> fields{resize(bits(arg("memRId"),2),geometry.idBits)};
      auto q=queue(("memoryRResponse"+Twine(i)).str(),8,land(arg("memRValid"),read),fields,pin(i,"memRReady"));
      con(pin(i,"memRValid"),q.valid);con(pin(i,"memRId"),q.fields[0]);readResponseReady=lor(readResponseReady,land(q.ready,read));
      con(pin(i,"memBValid"),land(arg("memBValid"),write));con(pin(i,"memBId"),resize(bits(arg("memBId"),2),geometry.idBits));
      writeResponseReady=lor(writeResponseReady,land(pin(i,"memBReady"),write));
    }
    con(arg("memRReady"),readResponseReady);con(arg("memBReady"),writeResponseReady);
    for(StringRef counter:{"misses","writebacks","refills"}){
      Value sum=pin(0,counter);
      for(unsigned i=1;i<banks;++i)sum=bits(b.create<AddPrimOp>(loc,sum,pin(i,counter)),31);
      con(arg(counter),sum);
    }
    Value peak=pin(0,"peakMSHRs");
    for(unsigned i=1;i<banks;++i)peak=mux(b.create<GTPrimOp>(loc,peak,pin(i,"peakMSHRs")),peak,pin(i,"peakMSHRs"));
    con(arg("peakMSHRs"),peak);return success();
  }
};
} // namespace

LogicalResult goldengate::materializeFASEDBankedLLCModel(CircuitOp circuit,
    unsigned banks,unsigned sets,FModuleOp &result,std::string &error){
  auto geometry=getFASEDGeometry(circuit);
  if(banks<2||!llvm::isPowerOf2_32(banks)||sets<4||sets>4096||!llvm::isPowerOf2_32(sets)||
      !validFASEDGeometry(geometry)||geometry.addrBits<=3||llvm::Log2_32(banks)+3>geometry.idBits){
    error="banked LLC requires power-of-two banks/sets and full bank plus eight-MSHR AXI ID space";return failure();
  }
  // Build in a private region. Nothing in the real circuit, including existing
  // module identities and result, changes on failure or before complete validation.
  OwningOpRef<ModuleOp> root=ModuleOp::create(circuit.getLoc());OpBuilder b(circuit.getContext());
  b.setInsertionPointToStart(root->getBody());auto staged=b.create<CircuitOp>(circuit.getLoc(),b.getStringAttr("GGFASEDLLCModel"));
  staged->setAttrs(circuit->getAttrs());staged.setName("GGFASEDLLCModel");
  FModuleOp context;
  for(auto module:circuit.getOps<FModuleOp>())if(module.getName()=="GGFASEDTokenEngine") {
    b.setInsertionPointToEnd(staged.getBodyBlock());context=cast<FModuleOp>(module->clone());b.insert(context.getOperation());
  }
  BankedBuilder builder(staged,banks,sets,geometry);
  if(failed(builder.build(error)))return failure();
  if(context)context.erase();
  for(auto module:staged.getOps<FModuleLike>())for(auto old:circuit.getOps<FModuleLike>())
    if(module.getModuleName()==old.getModuleName()){
      error="banked LLC generated module symbol already exists: "+module.getModuleName().str();return failure();
    }
  if(failed(verify(*root))){error="banked LLC generated invalid FIRRTL";return failure();}
  auto output=builder.top;
  for(auto module:llvm::make_early_inc_range(staged.getOps<FModuleLike>()))
    module->moveBefore(circuit.getBodyBlock(),circuit.getBodyBlock()->end());
  result=output;return success();
}
