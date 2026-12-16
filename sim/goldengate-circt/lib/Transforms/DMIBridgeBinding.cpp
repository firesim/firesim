// See LICENSE for license details.
#include "goldengate/DMIBridge.h"
#include "goldengate/RegisterBankAXI.h"
#include "goldengate/RetainedAnnotationTargets.h"
#include "goldengate/TargetUtils.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/Verifier.h"
#include "mlir/IR/OwningOpRef.h"
#include <array>
#include <set>
using namespace mlir;
using namespace circt::firrtl;
using namespace goldengate;
namespace {
FModuleOp find(CircuitOp c,StringRef name) {
  for(auto m:c.getOps<FModuleOp>())if(m.getName()==name)return m;return {};
}
SmallVector<DictionaryAttr> constructors(CircuitOp c) {
  SmallVector<DictionaryAttr> result;
  if(auto raw=c->getAttrOfType<ArrayAttr>("rawAnnotations"))for(auto attr:raw)
    if(auto row=dyn_cast<DictionaryAttr>(attr))
      if(row.getAs<StringAttr>("class")==AnnotationClasses::BridgeIO &&
         row.getAs<StringAttr>("widgetClass")=="firechip.goldengateimplementations.DMIBridgeModule")result.push_back(row);
  return result;
}
LogicalResult materialize(CircuitOp c,unsigned bits,unsigned ids,
    SmallVectorImpl<FModuleOp> &hosts,std::string &error) {
  unsigned count;if(failed(getDMIBridgeCount(c,count,error)))return failure();
  if(!count||bits<6||bits>63||!ids||ids>64){error="DMI hosts need retained constructors and supported AXI control geometry";return failure();}
  OpBuilder b(c.getContext());
  for(auto [i,row]:llvm::enumerate(constructors(c))) {
    auto key=row.getAs<DictionaryAttr>("widgetConstructorKey");FModuleOp bank,host;
    auto bankName=indexedDMIName("GGDMIBridge",i),hostName=indexedDMIName("GGDMIBridgeAXI",i),adapter=indexedDMIName("GGDMIMCRFile",i);
    if(failed(materializeDMIBridge(c,key,bankName,bank,error))||
       failed(materializeRegisterBankAXI(c,bank,bits,ids,hostName,adapter,host,error)))return failure();
    host->setAttr("goldengate.dmiHost",b.getDictionaryAttr({
      b.getNamedAttr("index",b.getI64IntegerAttr(i)),b.getNamedAttr("widgetModule",b.getStringAttr(bankName)),
      b.getNamedAttr("mcrModule",b.getStringAttr(adapter)),b.getNamedAttr("constructor",key)}));
    hosts.push_back(host);
  }
  return success();
}
struct Plan {
  FModuleOp host;unsigned bridgeIndex,ports[5],channels[5];
  unsigned clock,reset;
};
// Every token is whole-port Decoupled. Forward payloads are checked by field
// name and width, permitting the source channel builder's reversed field order.
LogicalResult plan(CircuitOp c,ArrayRef<FModuleOp> hosts,SmallVectorImpl<Plan> &plans,std::string &error) {
  auto reject=[&](StringRef s){error=s.str();return failure();};
  unsigned count;if(failed(getDMIBridgeCount(c,count,error)))return failure();
  auto top=find(c,c.getName());auto raw=c->getAttrOfType<ArrayAttr>("rawAnnotations");
  if(!count||hosts.size()!=count||!top||!raw)return reject("DMI attachment needs its active boundary and every constructor-ordered host");
  bool used=false;c.walk([&](InstanceOp i){used|=i.getModuleName()==top.getName();});
  if(used)return reject("DMI attachment needs an uninstantiated active top");
  auto bit=UIntType::get(c.getContext(),1);std::optional<unsigned> clock,reset;
  for(auto [i,p]:llvm::enumerate(top.getPorts())) {
    if(p.name=="hostClock"&&isa<ClockType>(p.type)&&p.direction==Direction::In)clock=i;
    if(p.name=="hostReset"&&p.type==bit&&p.direction==Direction::In)reset=i;
  }
  if(!clock||!reset)return reject("DMI attachment requires hostClock and hostReset");
  auto field=[&](BundleType t,StringRef name,FIRRTLBaseType expected,bool flip=false) {
    auto f=t?t.getElement(name):std::nullopt;return f&&f->type==expected&&f->isFlip==flip;
  };
  std::set<unsigned> consumed;unsigned index=0;
  for(auto [ri,attr]:llvm::enumerate(raw)) {
    auto row=dyn_cast<DictionaryAttr>(attr);
    if(!row||row.getAs<StringAttr>("class")!=AnnotationClasses::BridgeIO||
       row.getAs<StringAttr>("widgetClass")!="firechip.goldengateimplementations.DMIBridgeModule")continue;
    auto key=row.getAs<DictionaryAttr>("widgetConstructorKey"),mapping=row.getAs<DictionaryAttr>("channelMapping");
    auto width=key?key.getAs<IntegerAttr>("addrBits"):IntegerAttr{};
    auto host=hosts[index];auto metadata=host?host->getAttrOfType<DictionaryAttr>("goldengate.dmiHost"):DictionaryAttr{};
    auto bank=find(c,indexedDMIName("GGDMIBridge",index));
    auto n=metadata?metadata.getAs<IntegerAttr>("index"):IntegerAttr{};
    if(!host||host->getParentOp()!=c||host.getName()!=indexedDMIName("GGDMIBridgeAXI",index)||
       !bank||!metadata||metadata.getAs<DictionaryAttr>("constructor")!=key||!n||n.getInt()!=index||
       bank->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor")!=key||
       !width||isa<BoolAttr>(width)||width.getValue().getBitWidth()>64||width.getInt()<0||width.getInt()>32||
       !mapping||mapping.size()!=5||host.getNumPorts()!=4||host.getPortName(2)!="hPort"||host.getPortName(3)!="ctrl"||
       host.getPortType(2)!=bank.getPortType(2)||host.getPortDirection(2)!=Direction::In||host.getPortDirection(3)!=Direction::In)
      return reject("DMI host order, constructor or original HostPort/control interface differs");
    if(find(c,indexedDMIName("GGDMIBridgeWrapper",index)))return reject("DMI channel wrapper already exists");
    for(auto p:top.getPorts())if(p.name==indexedDMIName("dmiBridge_ctrl",index))return reject("DMI control port already exists");
    Plan p{};p.host=host;p.bridgeIndex=ri;p.clock=*clock;p.reset=*reset;
    const StringRef names[]{"debug_req_rev","debug_resp_fwd","reset","debug_req_fwd","debug_resp_rev"};
    Attribute sharedClock;
    for(unsigned j=0;j<5;++j) {
      auto name=mapping.getAs<StringAttr>(names[j]);DictionaryAttr channel;
      if(!name)return reject("DMI five-channel mapping is incomplete");
      for(auto [ci,a]:llvm::enumerate(raw))if(auto d=dyn_cast<DictionaryAttr>(a))
        if(d.getAs<StringAttr>("class")==AnnotationClasses::ChannelConnection&&d.getAs<StringAttr>("globalName")==name) {
          if(channel)return reject("DMI channel global name is duplicated");channel=d;p.channels[j]=ci;
        }
      auto info=channel?channel.getAs<DictionaryAttr>("channelInfo"):DictionaryAttr{};
      auto cls=info?info.getAs<StringAttr>("class"):StringAttr{};
      auto endpoints=channel?channel.getAs<ArrayAttr>(j<3?"sources":"sinks"):ArrayAttr{};
      auto other=channel?channel.getAs<ArrayAttr>(j<3?"sinks":"sources"):ArrayAttr{};
      bool forward=j==1||j==3;
      unsigned members=j==1?3:j==3?4:1;
      if(!cls||cls.getValue()!=(j==2?AnnotationClasses::PipeChannel:forward?AnnotationClasses::DecoupledForwardChannel:AnnotationClasses::DecoupledReverseChannel)||
         !endpoints||endpoints.size()!=members||(other&&!other.empty()))return reject("DMI requires source-only and sink-only Pipe/Decoupled channels");
      if(j==2) {
        auto latency=info.getAs<IntegerAttr>("latency");
        if(!latency||isa<BoolAttr>(latency)||latency.getValue().getBitWidth()>64||latency.getInt()!=1)return reject("DMI reset needs a latency-one pipe");
      }
      auto channelClock=channel.get("clock");
      if(!channelClock||(sharedClock&&sharedClock!=channelClock))return reject("DMI channels must share one clock per instance");
      sharedClock=channelClock;
      auto first=dyn_cast<StringAttr>(endpoints[0]);auto resolved=first?resolveAnnotationTarget(c,first.getValue(),error):std::nullopt;
      if(!resolved||resolved->module!=top||!resolved->port)return reject("DMI endpoint is not an active boundary port");
      unsigned port=*resolved->port;auto token=dyn_cast<BundleType>(top.getPortType(port));
      if(!token||token.getNumElements()!=3||!field(token,"ready",bit,true)||!field(token,"valid",bit)||
         !token.getElement("bits")||token.getElement("bits")->isFlip||top.getPortDirection(port)!=(j<3?Direction::Out:Direction::In)||
         !consumed.insert(port).second)return reject("DMI token shape, direction or independent port ownership differs");
      auto payload=token.getElement("bits")->type;unsigned base=token.getFieldID(*token.getElementIndex("bits"));
      std::set<unsigned> expected;
      if(forward) {
        auto valid=dyn_cast<BundleType>(payload);
        if(!valid||valid.getNumElements()!=2||!field(valid,"valid",bit)||!valid.getElement("bits")||valid.getElement("bits")->isFlip)
          return reject("DMI forward channel needs a valid and DMI payload");
        auto data=dyn_cast<BundleType>(valid.getElement("bits")->type);
        if(!data||data.getNumElements()!=(j==1?2:3)||!field(data,"data",UIntType::get(c.getContext(),32))||
           !field(data,j==1?"resp":"op",UIntType::get(c.getContext(),2))||
           (j==3&&!field(data,"addr",UIntType::get(c.getContext(),width.getInt()))))return reject("DMI request/response fields differ from original constructor widths");
        expected.insert(base+valid.getFieldID(*valid.getElementIndex("valid")));
        auto dataBase=base+valid.getFieldID(*valid.getElementIndex("bits"));
        for(unsigned k=0;k<data.getNumElements();++k)expected.insert(dataBase+data.getFieldID(k));
      } else {if(payload!=bit)return reject("DMI reverse/reset payload needs UInt<1>");expected.insert(base);}
      for(auto endpoint:endpoints) {
        auto spelling=dyn_cast<StringAttr>(endpoint);auto t=spelling?resolveAnnotationTarget(c,spelling.getValue(),error):std::nullopt;
        if(!t||t->module!=top||t->port!=port||!t->fieldID||!expected.erase(*t->fieldID))return reject("DMI payload endpoint set is missing, duplicated or inconsistent");
      }
      p.ports[j]=port;
    }
    for(unsigned j:{1u,3u}) {
      auto info=cast<DictionaryAttr>(raw[p.channels[j]]).getAs<DictionaryAttr>("channelInfo");
      for(bool valid:{false,true}) {
        unsigned port=p.ports[valid?j:j==1?4:0];auto token=cast<BundleType>(top.getPortType(port));
        unsigned id=token.getFieldID(*token.getElementIndex("bits"));
        if(valid){auto payload=cast<BundleType>(token.getElement("bits")->type);id+=payload.getFieldID(*payload.getElementIndex("valid"));}
        auto spelling=info.getAs<StringAttr>(valid?(j==1?"validSource":"validSink"):(j==1?"readySink":"readySource"));
        auto t=spelling?resolveAnnotationTarget(c,spelling.getValue(),error):std::nullopt;
        if(!t||t->module!=top||t->port!=port||t->fieldID!=id)return reject("DMI forward and reverse descriptors disagree on their handshake");
      }
    }
    plans.push_back(p);++index;
  }
  return success();
}
}
LogicalResult goldengate::materializeDMIBridgeHosts(CircuitOp c,unsigned bits,unsigned ids,
    SmallVectorImpl<FModuleOp> &hosts,std::string &error) {
  OwningOpRef<CircuitOp> staged(cast<CircuitOp>(c->clone()));SmallVector<FModuleOp> probe,result;
  if(failed(materialize(*staged,bits,ids,probe,error))||failed(verify(*staged)))return failure();
  if(failed(materialize(c,bits,ids,result,error)))return failure();
  hosts.assign(result.begin(),result.end());return success();
}
LogicalResult goldengate::attachDMIBridgeHosts(CircuitOp c,ArrayRef<FModuleOp> hosts,std::string &error) {
  SmallVector<Plan> plans;if(failed(plan(c,hosts,plans,error)))return failure();
  auto *ctx=c.getContext();OpBuilder b(ctx);auto loc=c.getLoc();
  auto field=[&](Value v,StringRef name)->Value{return b.create<SubfieldOp>(loc,v,name);};
  auto both=[&](Value a,Value d)->Value{return b.create<AndPrimOp>(loc,a,d);};
  auto connect=[&](Value d,Value s){b.create<ConnectOp>(loc,d,s);};
  auto strict=[&](Value d,Value s){b.create<StrictConnectOp>(loc,d,s);};
  // Original top indices remain stable among copied ports; later constructors
  // resolve their original names after each predecessor wrapper is inserted.
  auto original=find(c,c.getName());SmallVector<std::array<std::string,5>> names;
  for(auto &p:plans){std::array<std::string,5> row;for(unsigned j=0;j<5;++j)row[j]=original.getPortName(p.ports[j]).str();names.push_back(row);}
  for(auto [index,p]:llvm::enumerate(plans)) {
    auto inner=find(c,c.getName());
    for(unsigned j=0;j<5;++j)for(unsigned k=0;k<inner.getNumPorts();++k)if(inner.getPortName(k)==names[index][j])p.ports[j]=k;
    SmallVector<PortInfo> ports;SmallVector<unsigned> copied;
    for(auto [i,port]:llvm::enumerate(inner.getPorts()))if(!llvm::is_contained(p.ports,i)){copied.push_back(i);ports.push_back(port);}
    ports.push_back({b.getStringAttr(indexedDMIName("dmiBridge_ctrl",index)),p.host.getPortType(3),Direction::In});
    auto wrapperName=indexedDMIName("GGDMIBridgeWrapper",index);
    b.setInsertionPointToEnd(c.getBodyBlock());auto wrapper=b.create<FModuleOp>(loc,b.getStringAttr(wrapperName),inner.getConventionAttr(),ports);
    b.setInsertionPointToStart(wrapper.getBodyBlock());auto sim=b.create<InstanceOp>(loc,inner,"sim"),dmi=b.create<InstanceOp>(loc,p.host,"dmi");
    std::optional<unsigned> clock,reset;
    for(auto [j,i]:llvm::enumerate(copied)) {
      auto external=wrapper.getArgument(j);connect(inner.getPortDirection(i)==Direction::In?sim.getResult(i):external,
        inner.getPortDirection(i)==Direction::In?external:sim.getResult(i));
      if(inner.getPortName(i)=="hostClock")clock=j;if(inner.getPortName(i)=="hostReset")reset=j;
    }
    strict(dmi.getResult(0),wrapper.getArgument(*clock));strict(dmi.getResult(1),wrapper.getArgument(*reset));
    connect(dmi.getResult(3),wrapper.getBodyBlock()->getArguments().back());
    Value h=dmi.getResult(2),hb=field(h,"hBits"),th=field(h,"toHost"),fh=field(h,"fromHost");
    strict(field(hb,"clock"),wrapper.getArgument(*clock));
    Value allValid=b.create<ConstantOp>(loc,UIntType::get(ctx,1),APInt(1,1)),allReady=allValid;
    for(unsigned j=0;j<3;++j)allValid=both(allValid,field(sim.getResult(p.ports[j]),"valid"));
    for(unsigned j=3;j<5;++j)allReady=both(allReady,field(sim.getResult(p.ports[j]),"ready"));
    strict(field(th,"hValid"),allValid);strict(field(fh,"hReady"),allReady);
    Value debug=field(hb,"debug"),req=field(debug,"req"),resp=field(debug,"resp");
    for(unsigned j=0;j<5;++j) {
      Value token=sim.getResult(p.ports[j]),gate=field(j<3?th:fh,j<3?"hReady":"hValid");
      for(unsigned k=j<3?0:3;k<(j<3?3:5);++k)if(k!=j)gate=both(gate,field(sim.getResult(p.ports[k]),j<3?"valid":"ready"));
      strict(field(token,j<3?"ready":"valid"),gate);Value payload=field(token,"bits");
      if(j==1||j==3) {
        Value target=j==1?resp:req;
        strict(j==1?field(target,"valid"):field(payload,"valid"),j==1?field(payload,"valid"):field(target,"valid"));
        auto data=cast<BundleType>(cast<BundleType>(inner.getPortType(p.ports[j])).getElement("bits")->type);
        auto fields=cast<BundleType>(data.getElement("bits")->type);
        for(auto f:fields.getElements()) {
          Value local=field(field(target,"bits"),f.name.getValue()),boundary=field(field(payload,"bits"),f.name.getValue());
          strict(j==1?local:boundary,j==1?boundary:local);
        }
      } else {
        Value target=j==2?field(hb,"reset"):field(j==0?req:resp,"ready");
        strict(j<3?target:payload,j<3?payload:target);
      }
    }
    auto raw=c->getAttrOfType<ArrayAttr>("rawAnnotations");SmallVector<Attribute> updated;
    std::string oldPrefix="~"+c.getName().str()+"|",newPrefix="~"+wrapperName+"|",modulePrefix=inner.getName().str()+">";
    for(auto a:raw)updated.push_back(mapRetainedAnnotationTargets(a,[&](StringAttr s) {
      if(s.getValue()=="~"+c.getName().str())return b.getStringAttr("~"+wrapperName);
      auto value=s.getValue();if(!value.consume_front(oldPrefix))return s;
      std::string suffix=value.str();auto local=value;
      if(local.consume_front(modulePrefix)) {
        auto port=local.take_front(local.find_first_of(".["));
        for(auto i:copied)if(port==inner.getPortName(i)){suffix.replace(0,modulePrefix.size(),wrapperName+">");break;}
      }
      return b.getStringAttr(newPrefix+suffix);
    }));
    NamedAttrList bridge(cast<DictionaryAttr>(updated[p.bridgeIndex]));
    auto bankName=indexedDMIName("GGDMIBridge",index);
    bridge.set("target",b.getStringAttr(newPrefix+bankName+">hPort"));updated[p.bridgeIndex]=bridge.getDictionary(ctx);
    const SmallVector<StringRef> paths[]{{"debug.req.ready"},{"debug.resp.bits.resp","debug.resp.bits.data","debug.resp.valid"},
      {"reset"},{"debug.req.bits.op","debug.req.bits.data","debug.req.bits.addr","debug.req.valid"},{"debug.resp.ready"}};
    for(unsigned j=0;j<5;++j) {
      NamedAttrList channel(cast<DictionaryAttr>(updated[p.channels[j]]));SmallVector<Attribute> endpoints;
      for(auto path:paths[j])endpoints.push_back(b.getStringAttr(newPrefix+bankName+">hPort.hBits."+path.str()));
      channel.set(j<3?"sinks":"sources",b.getArrayAttr(endpoints));updated[p.channels[j]]=channel.getDictionary(ctx);
    }
    c->setAttr("rawAnnotations",b.getArrayAttr(updated));c.setName(wrapperName);
  }
  return success();
}
