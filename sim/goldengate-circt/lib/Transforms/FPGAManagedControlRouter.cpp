// See LICENSE for license details.
// Oracle: junctions/nasti.scala NastiRouter and junctions/ReorderQueue.scala.
#include "goldengate/FPGAManagedControlRouter.h"
#include "goldengate/ControlErrorSlave.h"
#include "goldengate/ControlRegionGeometry.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Verifier.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/Support/MathExtras.h"
#include <functional>
using namespace mlir;
using namespace circt::firrtl;

LogicalResult goldengate::materializeFPGAManagedControlRouter(CircuitOp circuit,
    const FPGAManagedControlRouterOptions &p, ArrayRef<ControlMMIORegion> regions,
    FModuleOp &router, std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(p.moduleName.empty()||!p.addressBits||p.addressBits>64||!p.idBits||p.idBits>30||
      !validControlRegionCount(regions.size()))return reject("FPGA control router requires a name, address width 1..64, ID width 1..30 and a nonempty representable region list");
  if((uint64_t(1)<<p.idBits)*regions.size()>uint64_t(INT32_MAX))
    return reject("FPGA control router tag-space/slave product overflows the original Scala Int queue-size expression");
  llvm::StringSet<> names;
  for(auto [i,r]:llvm::enumerate(regions)) {
    if(r.name.empty()||!names.insert(r.name).second||!llvm::isPowerOf2_64(r.size)||r.start%r.size||
        r.start>UINT64_MAX-(r.size-1)||
        (p.addressBits<64&&(r.start>=(uint64_t(1)<<p.addressBits)||r.size>(uint64_t(1)<<p.addressBits)-r.start)))
      return reject("FPGA control router requires unique, aligned, representable power-of-two regions");
    for(auto prior:regions.take_front(i))if(r.start<=prior.start+prior.size-1&&prior.start<=r.start+r.size-1)
      return reject("FPGA control router regions overlap");
  }
  std::string errorName=p.moduleName+"Error";
  for(auto m:circuit.getOps<FModuleLike>())if(m.getModuleName()==p.moduleName||m.getModuleName()==errorName)
    return reject("FPGA control router module name collides");
  auto *ctx=circuit.getContext();OpBuilder b(ctx);auto loc=circuit.getLoc();
  auto u=[&](unsigned w){return UIntType::get(ctx,w);};
  auto scratch=OwningOpRef<ModuleOp>(ModuleOp::create(loc));b.setInsertionPointToStart(scratch->getBody());
  auto c=b.create<CircuitOp>(loc,b.getStringAttr("RouterSeed"));c->setAttr("rawAnnotations",b.getArrayAttr({}));
  b.setInsertionPointToEnd(c.getBodyBlock());
  auto seed=b.create<FModuleOp>(loc,b.getStringAttr("RouterSeed"),ConventionAttr::get(ctx,Convention::Internal),
      ArrayRef<PortInfo>{{b.getStringAttr("hostClock"),ClockType::get(ctx),Direction::In},{b.getStringAttr("hostReset"),u(1),Direction::In}});
  // Reuse the already source-verified error endpoint, including queue timing
  // and invalid-address print behavior. Its construction wrapper is discarded.
  if(failed(addControlErrorSlave(c,p.addressBits,p.idBits,"RouterSeed",error)))return failure();
  FModuleOp endpoint;
  for(auto m:llvm::make_early_inc_range(c.getOps<FModuleOp>())){
    if(m.getName()=="GGControlErrorSlave")endpoint=m;else m.erase();
  }
  endpoint.setName(errorName);
  const unsigned n=regions.size(),total=n+1,iw=controlRouteWidth(n);
  struct Field{const char *name;unsigned width;};
  const Field addressFields[]{{"addr",p.addressBits},{"len",8},{"size",3},{"burst",2},{"lock",1},{"cache",4},{"prot",3},{"qos",4},{"region",4},{"id",p.idBits},{"user",1}};
  const Field writeFields[]{{"data",32},{"last",1},{"id",p.idBits},{"strb",4},{"user",1}};
  const Field bFields[]{{"resp",2},{"id",p.idBits},{"user",1}};
  const Field rFields[]{{"resp",2},{"data",32},{"last",1},{"id",p.idBits},{"user",1}};
  auto payload=[&](ArrayRef<Field> fs){SmallVector<BundleType::BundleElement> es;for(auto f:fs)es.push_back({b.getStringAttr(f.name),false,u(f.width)});return BundleType::get(ctx,es);};
  auto token=[&](ArrayRef<Field> fs){return BundleType::get(ctx,{{b.getStringAttr("ready"),true,u(1)},{b.getStringAttr("valid"),false,u(1)},{b.getStringAttr("bits"),false,payload(fs)}});};
  auto ctrl=BundleType::get(ctx,{{b.getStringAttr("aw"),false,token(addressFields)},{b.getStringAttr("w"),false,token(writeFields)},{b.getStringAttr("b"),true,token(bFields)},{b.getStringAttr("ar"),false,token(addressFields)},{b.getStringAttr("r"),true,token(rFields)}});
  SmallVector<PortInfo> ports{{b.getStringAttr("clock"),ClockType::get(ctx),Direction::In},{b.getStringAttr("reset"),u(1),Direction::In},{b.getStringAttr("master"),ctrl,Direction::In}};
  for(unsigned i=0;i<n;++i)ports.push_back({b.getStringAttr("slave_"+std::to_string(i)),ctrl,Direction::Out});
  b.setInsertionPointToEnd(c.getBodyBlock());auto host=b.create<FModuleOp>(loc,b.getStringAttr(p.moduleName),ConventionAttr::get(ctx,Convention::Internal),ports);c.setName(p.moduleName);
  SmallVector<Attribute> catalog;
  for(auto [i,r]:llvm::enumerate(regions))catalog.push_back(b.getDictionaryAttr({b.getNamedAttr("name",b.getStringAttr(r.name)),b.getNamedAttr("start",b.getI64IntegerAttr(r.start)),b.getNamedAttr("size",b.getI64IntegerAttr(r.size)),b.getNamedAttr("slave",b.getI32IntegerAttr(i))}));
  host->setAttr("goldengate.controlRegions",b.getArrayAttr(catalog));
  host->setAttr("goldengate.controlAddressBits",b.getI32IntegerAttr(p.addressBits));host->setAttr("goldengate.controlIDBits",b.getI32IntegerAttr(p.idBits));
  b.setInsertionPointToStart(host.getBodyBlock());
  auto arg=[&](unsigned i){return host.getArgument(i);};
  auto k=[&](unsigned w,uint64_t x)->Value{return b.create<ConstantOp>(loc,u(w),APInt(w,x));};
  auto set=[&](Value d,Value s){b.create<StrictConnectOp>(loc,d,s);};
  auto field=[&](Value v,StringRef f)->Value{return b.create<SubfieldOp>(loc,v,f);};
  auto bits=[&](Value v,StringRef f)->Value{return field(field(v,"bits"),f);};
  auto land=[&](Value a,Value z)->Value{return b.create<AndPrimOp>(loc,a,z);};
  auto lor=[&](Value a,Value z)->Value{return b.create<OrPrimOp>(loc,a,z);};
  auto inv=[&](Value v)->Value{return b.create<NotPrimOp>(loc,v);};
  auto mux=[&](Value s,Value y,Value z)->Value{return b.create<MuxPrimOp>(loc,s,y,z);};
  auto eq=[&](Value a,Value z)->Value{return b.create<EQPrimOp>(loc,a,z);};
  auto reg=[&](unsigned w,StringRef name,bool reset,uint64_t init=0)->Value{
    if(reset)return b.create<RegResetOp>(loc,u(w),arg(0),arg(1),k(w,init),name).getResult();
    return b.create<RegOp>(loc,u(w),arg(0),name).getResult();
  };
  auto wire=[&](StringRef name,unsigned w)->Value{return b.create<WireOp>(loc,u(w),name).getResult();};
  Value zero=k(1,0),one=k(1,1);auto endpointInstance=b.create<InstanceOp>(loc,endpoint,"error");
  auto ep=[&](StringRef name)->Value{for(auto [i,p]:llvm::enumerate(endpoint.getPorts()))if(p.name==name)return endpointInstance.getResult(i);llvm_unreachable("error endpoint port");};
  set(ep("clock"),arg(0));set(ep("reset"),arg(1));
  // Error channels are represented by maps of their already typed leaves.
  SmallVector<Value> slaves;for(unsigned i=0;i<n;++i)slaves.push_back(arg(3+i));
  auto sv=[&](unsigned i,StringRef ch,StringRef leaf)->Value{
    if(i<n){auto v=field(slaves[i],ch);return leaf=="ready"||leaf=="valid"?field(v,leaf):bits(v,leaf);}
    return ep(ch.str()+"_"+(leaf=="ready"||leaf=="valid"?leaf.str():"bits_"+leaf.str()));
  };
  auto master=[&](StringRef ch,StringRef leaf)->Value{auto v=field(arg(2),ch);return leaf=="ready"||leaf=="valid"?field(v,leaf):bits(v,leaf);};
  auto select=[&](Value index,ArrayRef<Value> values)->Value{Value v=values[0];for(unsigned i=1;i<values.size();++i)v=mux(eq(index,k(iw,i)),values[i],v);return v;};
  SmallVector<Value> bFire,rFire,bTags,rTags;
  // Chisel RRArbiter has an unreset lastGrant and prefix permission ready
  // signals, including ready on invalid sources. Preserve every output pin.
  Value lastGrant=reg(iw,"b_lastGrant",false),bChosen=k(iw,n);
  SmallVector<Value> masks,mp{zero},vp{zero};
  for(unsigned i=0;i<total;++i){auto mask=b.create<GTPrimOp>(loc,k(iw,i),lastGrant).getResult();masks.push_back(mask);mp.push_back(lor(mp.back(),land(sv(i,"b","valid"),mask)));vp.push_back(lor(vp.back(),sv(i,"b","valid")));}
  for(int i=int(total)-2;i>=0;--i)bChosen=mux(sv(i,"b","valid"),k(iw,i),bChosen);
  for(int i=int(total)-1;i>=1;--i)bChosen=mux(land(sv(i,"b","valid"),masks[i]),k(iw,i),bChosen);
  SmallVector<Value> bVal;for(unsigned i=0;i<total;++i)bVal.push_back(sv(i,"b","valid"));
  auto bValid=select(bChosen,bVal);set(master("b","valid"),bValid);
  for(auto f:bFields){SmallVector<Value> vs;for(unsigned i=0;i<total;++i)vs.push_back(sv(i,"b",f.name));set(master("b",f.name),select(bChosen,vs));}
  for(unsigned i=0;i<total;++i){auto ready=land(master("b","ready"),lor(land(inv(mp[i]),masks[i]),land(inv(mp.back()),inv(vp[i]))));set(sv(i,"b","ready"),ready);bFire.push_back(land(ready,sv(i,"b","valid")));bTags.push_back(sv(i,"b","id"));}
  set(lastGrant,mux(land(master("b","ready"),bValid),bChosen,lastGrant));
  // HellaPeekingArbiter rotates after the last acquired source and holds a
  // burst across both output stalls and gaps in the selected source's valid.
  Value lockIdx=reg(iw,"r_lockIdx",true),locked=reg(1,"r_locked",true),choice=k(iw,0);
  for(unsigned start=0;start<total;++start){Value candidate=k(iw,start);for(unsigned offset=total-1;offset>0;--offset){unsigned i=(start+offset)%total;candidate=mux(sv(i,"r","valid"),k(iw,i),candidate);}choice=mux(eq(lockIdx,k(iw,start)),candidate,choice);}
  auto chosen=mux(locked,lockIdx,choice);SmallVector<Value> rVal,rLast;for(unsigned i=0;i<total;++i){rVal.push_back(sv(i,"r","valid"));rLast.push_back(sv(i,"r","last"));}
  auto rValid=select(chosen,rVal),rLastValue=select(chosen,rLast),rAccepted=land(master("r","ready"),rValid);set(master("r","valid"),rValid);
  for(auto f:rFields){SmallVector<Value> vs;for(unsigned i=0;i<total;++i)vs.push_back(sv(i,"r",f.name));set(master("r",f.name),select(chosen,vs));}
  for(unsigned i=0;i<total;++i){auto ready=land(master("r","ready"),eq(chosen,k(iw,i)));set(sv(i,"r","ready"),ready);rFire.push_back(land(land(ready,sv(i,"r","valid")),sv(i,"r","last")));rTags.push_back(sv(i,"r","id"));}
  set(lockIdx,mux(land(rAccepted,inv(locked)),choice,lockIdx));set(locked,mux(rAccepted,inv(rLastValue),locked));
  // Only ready/matches from the source ReorderQueue are used by NastiRouter;
  // its route data output is dead. Implement all three actual storage modes.
  auto tracker=[&](StringRef label,Value tag,Value push,ArrayRef<Value> retire,ArrayRef<Value> tags)->Value{
    const uint64_t tagSpace=uint64_t(1)<<p.idBits;
    const unsigned size=std::min<uint64_t>(tagSpace*n,64);
    SmallVector<Value> readySlots,matches;
    auto slotOf=[&](Value value)->Value{if(p.idBits<=6)return value;return b.create<BitsPrimOp>(loc,value,5,0);};
    auto high=[&](Value value)->Value{return b.create<BitsPrimOp>(loc,value,p.idBits-1,6);};
    if(size>tagSpace){
      unsigned depth=size/tagSpace,cw=llvm::Log2_64_Ceil(uint64_t(depth)+1);
      SmallVector<Value> count;
      for(unsigned i=0;i<tagSpace;++i){auto countValue=reg(cw,label.str()+"_count_"+std::to_string(i),true);count.push_back(countValue);readySlots.push_back(inv(eq(countValue,k(cw,depth))));
        Value put=land(push,eq(tag,k(p.idBits,i))),pop=zero;
        for(unsigned j=0;j<retire.size();++j)pop=lor(pop,land(retire[j],eq(tags[j],k(p.idBits,i))));
        pop=land(pop,inv(eq(countValue,k(cw,0))));
        auto inc=b.create<BitsPrimOp>(loc,b.create<AddPrimOp>(loc,countValue,k(cw,1)),cw-1,0).getResult();
        auto dec=b.create<BitsPrimOp>(loc,b.create<SubPrimOp>(loc,countValue,k(cw,1)),cw-1,0).getResult();
        set(countValue,mux(land(put,inv(pop)),inc,mux(land(pop,inv(put)),dec,countValue)));
      }
      for(auto responseTag:tags){Value match=zero;for(unsigned i=0;i<tagSpace;++i)match=lor(match,land(eq(responseTag,k(p.idBits,i)),inv(eq(count[i],k(cw,0)))));matches.push_back(match);}
    }else{
      SmallVector<Value> free,upper;
      for(unsigned i=0;i<size;++i){free.push_back(reg(1,label.str()+"_free_"+std::to_string(i),true,1));readySlots.push_back(free.back());if(p.idBits>6)upper.push_back(reg(p.idBits-6,label.str()+"_tag_"+std::to_string(i),false));
        Value put=land(push,eq(slotOf(tag),k(std::min(p.idBits,6u),i))),pop=zero;
        for(unsigned j=0;j<retire.size();++j)pop=lor(pop,land(retire[j],eq(slotOf(tags[j]),k(std::min(p.idBits,6u),i))));
        set(free.back(),mux(pop,one,mux(put,zero,free.back())));
        if(p.idBits>6)set(upper.back(),mux(put,high(tag),upper.back()));
      }
      for(auto responseTag:tags){Value match=zero;for(unsigned i=0;i<size;++i){Value term=land(eq(slotOf(responseTag),k(std::min(p.idBits,6u),i)),inv(free[i]));if(p.idBits>6)term=land(term,eq(upper[i],high(responseTag)));match=lor(match,term);}matches.push_back(match);}
    }
    for(unsigned i=0;i<retire.size();++i)b.create<AssertOp>(loc,arg(0),lor(inv(retire[i]),matches[i]),inv(arg(1)),label.str()+" "+std::to_string(i)+" tried to dequeue untracked transaction",ValueRange{},"");
    Value ready=zero;for(unsigned i=0;i<size&&i<readySlots.size();++i)ready=lor(ready,land(eq(slotOf(tag),k(std::min(p.idBits,6u),i)),readySlots[i]));return ready;
  };
  auto arPush=wire("ar_push",1),awPush=wire("aw_push",1);
  auto arReady=tracker("ar_queue",master("ar","id"),arPush,rFire,rTags),awReady=tracker("aw_queue",master("aw","id"),awPush,bFire,bTags);
  unsigned qw=std::max(1u,llvm::Log2_64_Ceil(n)),cw=llvm::Log2_64_Ceil(uint64_t(n)+1);
  auto head=reg(qw,"w_head",true),tail=reg(qw,"w_tail",true),count=reg(cw,"w_count",true);
  Value queueReady=inv(eq(count,k(cw,n))),queueValid=inv(eq(count,k(cw,0)));
  SmallVector<Value> routeMemory;for(unsigned i=0;i<n;++i)routeMemory.push_back(reg(n,"w_route_"+std::to_string(i),false));
  Value wRoute=routeMemory[0];for(unsigned i=1;i<n;++i)wRoute=mux(eq(head,k(qw,i)),routeMemory[i],wRoute);
  auto route=[&](StringRef ch){SmallVector<Value> matches;for(auto r:regions){auto addr=master(ch,"addr");Value ge=b.create<GEQPrimOp>(loc,addr,k(p.addressBits,r.start));Value le=b.create<LEQPrimOp>(loc,addr,k(p.addressBits,r.start+r.size-1));matches.push_back(land(ge,le));}return matches;};
  auto awRoute=route("aw"),arRoute=route("ar");SmallVector<Value> wRoutes;for(unsigned i=0;i<n;++i)wRoutes.push_back(b.create<BitsPrimOp>(loc,wRoute,i,i));
  auto noRoute=[&](ArrayRef<Value> route){Value any=zero;for(auto v:route)any=lor(any,v);return inv(any);};
  awRoute.push_back(noRoute(awRoute));arRoute.push_back(noRoute(arRoute));wRoutes.push_back(noRoute(wRoutes));
  auto selectedReady=[&](StringRef ch,ArrayRef<Value> route){Value value=zero;for(unsigned i=0;i<total;++i)value=mux(route[i],sv(i,ch,"ready"),value);return value;};
  auto awSlaveReady=selectedReady("aw",awRoute),arSlaveReady=selectedReady("ar",arRoute),wSlaveReady=selectedReady("w",wRoutes);
  set(master("aw","ready"),land(land(queueReady,awReady),awSlaveReady));set(master("ar","ready"),land(arReady,arSlaveReady));set(master("w","ready"),land(queueValid,wSlaveReady));
  Value awValid=land(land(master("aw","valid"),queueReady),awReady),arValid=land(master("ar","valid"),arReady),wValid=land(master("w","valid"),queueValid);
  Value awFire=land(awValid,awSlaveReady),arFire=land(arValid,arSlaveReady),wPop=land(land(wValid,wSlaveReady),master("w","last"));set(awPush,awFire);set(arPush,arFire);
  for(unsigned i=0;i<total;++i){
    set(sv(i,"aw","valid"),land(awValid,awRoute[i]));set(sv(i,"ar","valid"),land(arValid,arRoute[i]));set(sv(i,"w","valid"),land(wValid,wRoutes[i]));
    for(auto ch:{"aw","ar"})for(auto f:addressFields)if(i<n||StringRef(f.name)=="addr"||StringRef(f.name)=="id"||(StringRef(ch)=="ar"&&StringRef(f.name)=="len"))set(sv(i,ch,f.name),master(ch,f.name));
    for(auto f:writeFields)if(i<n||StringRef(f.name)=="last")set(sv(i,"w",f.name),master("w",f.name));
  }
  auto advance=[&](Value pointer){Value inc=b.create<BitsPrimOp>(loc,b.create<AddPrimOp>(loc,pointer,k(qw,1)),qw-1,0);return mux(eq(pointer,k(qw,n-1)),k(qw,0),inc);};
  set(head,mux(wPop,advance(head),head));set(tail,mux(awFire,advance(tail),tail));
  Value inc=b.create<BitsPrimOp>(loc,b.create<AddPrimOp>(loc,count,k(cw,1)),cw-1,0),dec=b.create<BitsPrimOp>(loc,b.create<SubPrimOp>(loc,count,k(cw,1)),cw-1,0);
  set(count,mux(land(awFire,inv(wPop)),inc,mux(land(wPop,inv(awFire)),dec,count)));
  Value awPacked=awRoute[n-1];for(int i=int(n)-2;i>=0;--i)awPacked=b.create<CatPrimOp>(loc,awPacked,awRoute[i]);
  for(unsigned i=0;i<n;++i)set(routeMemory[i],mux(land(awFire,eq(tail,k(qw,i))),awPacked,routeMemory[i]));
  if(failed(verify(*scratch)))return reject("FPGA control router produced invalid staged FIRRTL");
  endpoint->moveBefore(circuit.getBodyBlock(),circuit.getBodyBlock()->end());host->moveBefore(circuit.getBodyBlock(),circuit.getBodyBlock()->end());router=host;return success();
}
