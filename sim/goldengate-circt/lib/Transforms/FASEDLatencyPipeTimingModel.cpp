// See LICENSE for license details.
// Oracle: TimingModel.scala, LatencyBandwidthPipe.scala and Util.scala.
#include "goldengate/FASEDLatencyPipeTimingModel.h"
#include "goldengate/FASEDAXI4Releaser.h"
#include "goldengate/FASEDGeometry.h"
#include "goldengate/FASEDLLCModel.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/OwningOpRef.h"
#include "mlir/IR/Verifier.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/Support/MathExtras.h"
#include <algorithm>
using namespace mlir;
using namespace circt::firrtl;

namespace {
LogicalResult buildModel(CircuitOp circuit, unsigned capacity, bool useLLC,
                         FModuleOp &result, std::string &error) {
  auto geometry = goldengate::getFASEDGeometry(circuit);
  FModuleOp llc, releaser;
  if ((useLLC && failed(goldengate::materializeFASEDLLCModel(circuit,llc,error))) ||
      failed(goldengate::materializeFASEDAXI4Releaser(circuit,releaser,error)))
    return failure();
  auto *ctx=circuit.getContext(); OpBuilder b(ctx); auto loc=circuit.getLoc();
  auto u=[&](unsigned w){return UIntType::get(ctx,w,false);};
  unsigned countBits=llvm::Log2_64_Ceil(capacity+1);
  SmallVector<PortInfo> ports;
  auto port=[&](StringRef n,unsigned w,Direction d){ports.push_back({b.getStringAttr(n),u(w),d});};
  auto in=[&](StringRef n,unsigned w=1){port(n,w,Direction::In);};
  auto out=[&](StringRef n,unsigned w=1){port(n,w,Direction::Out);};
  ports.push_back({b.getStringAttr("clock"),ClockType::get(ctx),Direction::In});
  in("reset");in("targetFire");
  for(auto ch:{"ar","aw"}) {
    std::string stem(ch);in(stem+"Valid");out(stem+"Ready");
    in(stem+"Id",geometry.idBits);in(stem+"Len",8);in(stem+"Addr",geometry.addrBits);in(stem+"Burst",2);
  }
  in("wValid");out("wReady");in("wLast");
  for(auto p:releaser.getPorts())
    if(p.getName()!="clock"&&p.getName()!="reset"&&p.getName()!="targetFire"&&!p.getName().starts_with("next"))
      ports.push_back(p);
  in("writeMaxReqs",countBits);in("readMaxReqs",countBits);
  in("writeLatency",32);in("readLatency",32);
  if(useLLC)for(auto p:llc.getPorts())
    if(llvm::is_contained(ArrayRef<StringRef>{"wayBits","setBits","blockBits","activeMSHRs"},p.getName()))
      ports.push_back(p);
  out("targetCycle",64);
  for(auto n:{"pendingReads","pendingAWReq","pendingWReq","awQueueCount","memWReqs"})out(n,countBits);
  for(auto n:{"totalReads","totalWrites","totalReadBeats","totalWriteBeats"})out(n,32);
  for(auto n:{"readOutstandingHistogram","writeOutstandingHistogram"})
    ports.push_back({b.getStringAttr(n),FVectorType::get(u(32),5),Direction::Out});
  if(useLLC)for(auto p:llc.getPorts())if(p.direction==Direction::Out)
    ports.push_back({b.getStringAttr(("llc_"+p.getName()).str()),p.type,Direction::Out});
  const std::string name="GGFASEDLatencyPipeTimingModel"+std::to_string(capacity)+(useLLC?"LLC":"");
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto model=b.create<FModuleOp>(loc,b.getStringAttr(name),ConventionAttr::get(ctx,Convention::Internal),ports);
  b.setInsertionPointToStart(model.getBodyBlock());
  auto arg=[&](StringRef n)->Value{for(unsigned i=0;i<ports.size();++i)if(ports[i].getName()==n)return model.getBodyBlock()->getArgument(i);llvm_unreachable("latency-pipe port");};
  auto con=[&](Value d,Value s){b.create<StrictConnectOp>(loc,d,s);};
  auto c=[&](unsigned w,uint64_t v)->Value{return b.create<ConstantOp>(loc,u(w),APInt(w,v));};
  auto a=[&](Value x,Value y)->Value{return b.create<AndPrimOp>(loc,x,y);};
  auto o=[&](Value x,Value y)->Value{return b.create<OrPrimOp>(loc,x,y);};
  auto n=[&](Value x)->Value{return b.create<NotPrimOp>(loc,x);};
  auto eq=[&](Value x,Value y)->Value{return b.create<EQPrimOp>(loc,x,y);};
  auto mux=[&](Value z,Value x,Value y)->Value{return b.create<MuxPrimOp>(loc,z,x,y);};
  auto trim=[&](Value x,unsigned w)->Value{return b.create<BitsPrimOp>(loc,x,w-1,0);};
  Value enabledReset=a(arg("reset"),arg("targetFire"));
  auto reg=[&](StringRef name,unsigned width)->Value{return b.create<RegResetOp>(loc,u(width),arg("clock"),enabledReset,c(width,0),name).getResult();};
  auto update=[&](Value r,Value value){con(r,mux(arg("targetFire"),value,r));};
  auto wire=[&](StringRef name,unsigned width)->Value{return b.create<WireOp>(loc,u(width),name).getResult();};
  auto inc=[&](Value v,unsigned w)->Value{return trim(b.create<AddPrimOp>(loc,v,c(w,1)),w);};
  Value assertionEnable=a(arg("targetFire"),n(arg("reset")));
  auto assertion=[&](Value predicate,StringRef message,StringRef name){b.create<AssertOp>(loc,arg("clock"),predicate,assertionEnable,message,ValueRange{},name);};
  auto release=b.create<InstanceOp>(loc,releaser,"release");
  InstanceOp cache;if(useLLC)cache=b.create<InstanceOp>(loc,llc,"llc");
  auto pin=[&](InstanceOp i,FModuleOp m,StringRef name)->Value{for(unsigned p=0;p<m.getNumPorts();++p)if(m.getPortName(p)==name)return i.getResult(p);llvm_unreachable("latency child port");};
  auto rp=[&](StringRef name){return pin(release,releaser,name);};
  auto lp=[&](StringRef name){return pin(cache,llc,name);};
  for(auto name:{"clock","reset","targetFire"}){con(rp(name),arg(name));if(useLLC)con(lp(name),arg(name));}
  for(auto p:releaser.getPorts())if(p.getName()!="clock"&&p.getName()!="reset"&&p.getName()!="targetFire"&&!p.getName().starts_with("next")) {
    if(p.direction==Direction::In)con(rp(p.getName()),arg(p.getName()));else con(arg(p.getName()),rp(p.getName()));
  }
  auto fire=[&](StringRef ch)->Value{return a(arg((ch+"Valid").str()),arg((ch+"Ready").str()));};
  Value arFire=fire("ar"),awFire=fire("aw"),wLastFire=a(fire("w"),arg("wLast"));
  Value rLastFire=a(fire("r"),arg("rLast")),bFire=fire("b");
  auto counter=[&](StringRef name,Value up,Value down,Value maximum)->Value{
    Value value=reg(name,countBits);
    Value plus=a(a(up,n(down)),b.create<LTPrimOp>(loc,value,maximum));
    Value minus=a(a(n(up),down),n(eq(value,c(countBits,0))));
    update(value,mux(plus,inc(value,countBits),mux(minus,trim(b.create<SubPrimOp>(loc,value,c(countBits,1)),countBits),value)));
    con(arg(name),value);return value;
  };
  Value reads=counter("pendingReads",arFire,rLastFire,arg("readMaxReqs"));
  Value aws=counter("pendingAWReq",awFire,bFire,arg("writeMaxReqs"));
  Value ws=counter("pendingWReq",wLastFire,bFire,arg("writeMaxReqs"));
  Value memArReady=b.create<LTPrimOp>(loc,reads,arg("readMaxReqs"));
  Value memAwReady=b.create<LTPrimOp>(loc,aws,arg("writeMaxReqs"));
  Value memWReady=b.create<LTPrimOp>(loc,ws,arg("writeMaxReqs"));
  if(useLLC) {
    for(auto name:{"arValid","arId","arLen","arAddr","awValid","awId","awLen","awAddr","wValid","wLast","wayBits","setBits","blockBits","activeMSHRs"})con(lp(name),arg(name));
    for(auto name:{"arReady","awReady","wReady"})con(arg(name),lp(name));
    con(lp("memArReady"),memArReady);con(lp("memAwReady"),memAwReady);con(lp("memWReady"),memWReady);
    for(auto ch:{"Read","Write"}) {
      std::string response=StringRef(ch)=="Read"?"rResp":"wResp",next="next"+std::string(ch);
      con(rp(next+"Valid"),lp(response+"Valid"));con(rp(next+"Id"),lp(response+"Id"));con(lp(response+"Ready"),rp(next+"Ready"));
    }
    con(rp("nextReadLen"),lp("rRespLen"));
    for(auto p:llc.getPorts())if(p.direction==Direction::Out)con(arg(("llc_"+p.getName()).str()),lp(p.getName()));
  } else {con(arg("arReady"),memArReady);con(arg("awReady"),memAwReady);con(arg("wReady"),memWReady);}
  auto request=[&](StringRef name)->Value{return useLLC?lp(("mem"+name).str()):arg((name.take_front(1).lower()+name.drop_front().str()));};
  Value memoryAR=a(request("ArValid"),memArReady),memoryAW=a(request("AwValid"),memAwReady);
  Value memoryW=a(a(request("WValid"),memWReady),request("WLast"));
  Value tCycle=reg("tCycle",64);update(tCycle,inc(tCycle,64));con(arg("targetCycle"),tCycle);
  struct Queue {Value ready,valid,head,count;};
  auto queue=[&](StringRef stem,unsigned width,Value valid,Value bits,Value ready)->Queue {
    unsigned pointerBits=std::max(1u,unsigned(llvm::Log2_64_Ceil(capacity)));
    Value ep=reg((stem+"Enq").str(),pointerBits),dp=reg((stem+"Deq").str(),pointerBits),mf=reg((stem+"Full").str(),1);
    Value same=eq(ep,dp),empty=a(same,n(mf)),full=a(same,mf),enqReady=n(full);
    Value push=a(a(enqReady,valid),n(a(empty,ready))),pop=a(n(empty),ready);
    auto advance=[&](Value p)->Value{return mux(eq(p,c(pointerBits,capacity-1)),c(pointerBits,0),inc(p,pointerBits));};
    update(ep,mux(push,advance(ep),ep));update(dp,mux(pop,advance(dp),dp));
    update(mf,mux(b.create<XorPrimOp>(loc,push,pop),push,mf));
    Value head=c(width,0);
    for(unsigned i=0;i<capacity;++i) {
      Value slot=b.create<RegOp>(loc,u(width),arg("clock"),(stem+"Data"+Twine(i)).str()).getResult();
      update(slot,mux(a(push,eq(ep,c(pointerBits,i))),bits,slot));
      head=mux(eq(dp,c(pointerBits,i)),slot,head);
    }
    Value count=reg((stem+"Count").str(),countBits);
    update(count,mux(b.create<XorPrimOp>(loc,push,pop),mux(push,inc(count,countBits),trim(b.create<SubPrimOp>(loc,count,c(countBits,1)),countBits)),count));
    return {enqReady,o(n(empty),valid),mux(empty,bits,head),count};
  };
  Value pair=wire("newWReq",1);
  auto awQueue=queue("awQueue",geometry.idBits,memoryAW,request("AwId"),pair);
  con(arg("awQueueCount"),awQueue.count);
  if(useLLC) {
    Value memWrites=counter("memWReqs",memoryW,pair,c(countBits,capacity));
    con(pair,o(o(a(b.create<GTPrimOp>(loc,memWrites,awQueue.count),memoryAW),
                 a(b.create<LTPrimOp>(loc,memWrites,awQueue.count),memoryW)),a(memoryW,memoryAW)));
  } else {
    con(arg("memWReqs"),c(countBits,0));
    con(pair,o(o(a(b.create<GTPrimOp>(loc,ws,aws),awFire),a(b.create<LTPrimOp>(loc,ws,aws),wLastFire)),a(wLastFire,awFire)));
  }
  assertion(o(awQueue.ready,n(memoryAW)),"AW queue in SplitTransaction timing model would overflow.","awQueueOverflow");
  for(bool read:{true,false}) {
    unsigned payloadBits=geometry.idBits+(read?8:0);
    Value latency=b.create<PadPrimOp>(loc,arg(read?"readLatency":"writeLatency"),64);
    Value deadline=trim(b.create<SubPrimOp>(loc,b.create<AddPrimOp>(loc,latency,tCycle),c(64,1)),64);
    Value metadata=read?Value(b.create<CatPrimOp>(loc,request("ArId"),request("ArLen"))):awQueue.head;
    Value ready=wire(read?"readPipeReady":"writePipeReady",1);
    Value valid=read?memoryAR:pair;
    auto q=queue(read?"readPipe":"writePipe",64+payloadBits,valid,b.create<CatPrimOp>(loc,deadline,metadata),ready);
    Value due=b.create<LEQPrimOp>(loc,b.create<BitsPrimOp>(loc,q.head,63+payloadBits,payloadBits),tCycle);
    Value completed=a(q.valid,due);
    Value id=b.create<BitsPrimOp>(loc,q.head,payloadBits-1,read?8:0);
    Value responseReady=useLLC?lp(read?"memRReady":"memBReady"):rp(read?"nextReadReady":"nextWriteReady");
    con(ready,a(responseReady,due));
    con(useLLC?lp(read?"memRValid":"memBValid"):rp(read?"nextReadValid":"nextWriteValid"),completed);
    con(useLLC?lp(read?"memRId":"memBId"):rp(read?"nextReadId":"nextWriteId"),id);
    if(read&&!useLLC)con(rp("nextReadLen"),b.create<BitsPrimOp>(loc,q.head,7,0));
    assertion(o(q.ready,n(valid)),read?"LBP read latency pipe would overflow.":"LBP write latency pipe would overflow.",read?"readPipeOverflow":"writePipeOverflow");
  }
  for(auto [name,event]:{std::pair<StringRef,Value>{"totalReads",arFire},{"totalWrites",awFire},{"totalReadBeats",fire("r")},{"totalWriteBeats",fire("w")}}) {
    Value value=reg(name,32);update(value,mux(event,inc(value,32),value));con(arg(name),value);
  }
  for(auto [name,count]:{std::pair<StringRef,Value>{"readOutstandingHistogram",reads},{"writeOutstandingHistogram",aws}}) {
    Value incremented=c(1,0);unsigned maximums[]={0,2,4,8};
    for(unsigned i=0;i<5;++i) {
      Value value=reg((name+Twine(i)).str(),32);
      if(i<4) {
        unsigned width=std::max(4u,countBits);
        Value matches=b.create<LEQPrimOp>(loc,b.create<PadPrimOp>(loc,count,width),c(width,maximums[i]));
        update(value,mux(a(n(incremented),matches),inc(value,32),value));incremented=o(incremented,matches);
      } else update(value,value);
      con(b.create<SubindexOp>(loc,arg(name),i),value);
    }
  }
  for(auto ch:{"ar","aw"}) {
    std::string stem(ch);Value burst=arg(stem+"Burst"),len=arg(stem+"Len");
    assertion(o(n(arg(stem+"Valid")),o(eq(burst,c(2,1)),a(eq(burst,c(2,0)),eq(len,c(8,0))))),
      "Memory model only supports incrementing or fixed (len=0) bursts",stem+"BurstProtocol");
    unsigned maximum=stem=="ar"?geometry.readBeats:geometry.writeBeats;
    assertion(o(n(fire(stem)),b.create<LEQPrimOp>(loc,len,c(8,maximum-1))),
      "Burst length exceeds selected memory-model maximum",stem+"BurstLength");
  }
  result=model;return success();
}
}

LogicalResult goldengate::materializeFASEDLatencyPipeTimingModel(
    CircuitOp circuit,unsigned capacity,bool useLLC,FModuleOp &result,std::string &error) {
  auto geometry=getFASEDGeometry(circuit);
  if(!validFASEDGeometry(geometry)||capacity==0||capacity>32||
      (useLLC&&(geometry.idBits<3||geometry.addrBits<=3))) {
    error="LatencyPipe requires valid constructor geometry, capacity1..32, and LLC ID bits at least three";return failure();
  }
  auto *ctx=circuit.getContext();OpBuilder b(ctx);
  OwningOpRef<ModuleOp> temporary=ModuleOp::create(circuit.getLoc());
  auto clone=cast<CircuitOp>(circuit->clone());temporary->getBody()->push_back(clone);
  llvm::StringSet<> original;
  for(auto m:circuit.getOps<FModuleLike>())original.insert(m.getModuleName());
  std::string name="GGFASEDLatencyPipeTimingModel"+std::to_string(capacity)+(useLLC?"LLC":"");
  if(original.contains(name)){error="LatencyPipe timing model symbol already exists";return failure();}
  FModuleOp model;
  if(failed(buildModel(clone,capacity,useLLC,model,error)))return failure();
  // A caller can stage a dependency cluster before creating its outer top.
  // Verify this complete new cluster under its own root; preserve the caller's
  // actual circuit identity when publishing only the appended modules.
  clone.setName(model.getName());
  if(failed(verify(*temporary))){error="LatencyPipe timing model produced invalid FIRRTL IR";return failure();}
  for(auto m:llvm::make_early_inc_range(clone.getOps<FModuleOp>()))if(!original.contains(m.getName()))
    m->moveBefore(circuit.getBodyBlock(),circuit.getBodyBlock()->end());
  result=model;return success();
}
