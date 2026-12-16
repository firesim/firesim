// See LICENSE for license details.
// Oracle: firechip GroundTestBridgeModule; Widget.genROReg/genCRFile;
// MCRIO.bindReg. In particular, success samples the live payload without a
// valid guard, and genROReg adds an unreset ReadWrite register whose MMIO write
// wins over its ordinary capture. Neither register advances on targetFire.
#include "goldengate/GroundTestBridge.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/TargetUtils.h"
#include "goldengate/RetainedAnnotationLiterals.h"
#include "goldengate/FIRRTLModuleEquivalence.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/OwningOpRef.h"
#include "mlir/IR/Verifier.h"
#include "circt/Dialect/FIRRTL/FIRRTLAnnotations.h"
#include "mlir/IR/Builders.h"
#include <functional>

using namespace mlir;
using namespace circt::firrtl;

namespace {
FModuleOp buildGroundTestBank(CircuitOp circuit,ConventionAttr convention) {
  auto *ctx=circuit.getContext();OpBuilder b(ctx);auto loc=circuit.getLoc();
  auto u=[&](unsigned width){return UIntType::get(ctx,width,false);};auto bit=u(1);
  auto token=BundleType::get(ctx,{{b.getStringAttr("ready"),true,bit},
      {b.getStringAttr("valid"),false,bit},{b.getStringAttr("bits"),false,bit}});
  constexpr StringLiteral helperName="GGGroundTestBridge";
  auto word=u(32);
  auto wordToken=BundleType::get(ctx,{{b.getStringAttr("ready"),true,bit},
      {b.getStringAttr("valid"),false,bit},{b.getStringAttr("bits"),false,word}});
  auto lanes=FVectorType::get(wordToken,1);
  auto mcr=BundleType::get(ctx,{{b.getStringAttr("read"),false,lanes},
      {b.getStringAttr("write"),true,lanes},{b.getStringAttr("wstrb"),true,u(4)}});
  auto hPort=BundleType::get(ctx,{{b.getStringAttr("success"),false,token}});
  SmallVector<PortInfo> helperPorts{
    {b.getStringAttr("clock"),ClockType::get(ctx),Direction::In},
    {b.getStringAttr("reset"),bit,Direction::In},
    {b.getStringAttr("hPort"),hPort,Direction::In},
    {b.getStringAttr("mcr"),mcr,Direction::Out}};
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto helper=b.create<FModuleOp>(loc,b.getStringAttr(helperName),convention,helperPorts);
  helper->setAttr("goldengate.mmioRegisters",b.getArrayAttr({b.getDictionaryAttr({
    b.getNamedAttr("name",b.getStringAttr("success")),b.getNamedAttr("offset",b.getI32IntegerAttr(0)),
    b.getNamedAttr("readable",b.getBoolAttr(true)),b.getNamedAttr("writeable",b.getBoolAttr(true))})}));
  b.setInsertionPointToStart(helper.getBodyBlock());
  auto arg=[&](unsigned i){return helper.getArgument(i);};
  auto field=[&](Value v,StringRef n)->Value{return b.create<SubfieldOp>(loc,v,n);};
  auto con=[&](Value d,Value s){b.create<StrictConnectOp>(loc,d,s);};
  Value zero=b.create<ConstantOp>(loc,bit,APInt(1,0)),one=b.create<ConstantOp>(loc,bit,APInt(1,1));
  Value success=b.create<RegResetOp>(loc,bit,arg(0),arg(1),zero,"successSticky").getResult();
  Value sampled=b.create<RegOp>(loc,bit,arg(0),"success").getResult();
  Value input=field(arg(2),"success");con(field(input,"ready"),one);
  con(success,b.create<OrPrimOp>(loc,success,field(input,"bits")));
  Value read=b.create<SubindexOp>(loc,field(arg(3),"read"),0);
  Value write=b.create<SubindexOp>(loc,field(arg(3),"write"),0);
  con(field(read,"valid"),one);con(field(read,"bits"),b.create<PadPrimOp>(loc,sampled,32));
  con(field(write,"ready"),one);
  Value written=b.create<BitsPrimOp>(loc,field(write,"bits"),0,0);
  con(sampled,b.create<MuxPrimOp>(loc,field(write,"valid"),written,success));

  return helper;
}
} // namespace

LogicalResult goldengate::validateGroundTestBridgeDefinition(CircuitOp circuit,
    FModuleOp bank,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(!circuit||!bank||bank->getParentOp()!=circuit||bank.getName()!="GGGroundTestBridge")
    return reject("GroundTest validation needs the actual local helper bank");
  OwningOpRef<ModuleOp> root=ModuleOp::create(circuit.getLoc());OpBuilder b(circuit.getContext());
  b.setInsertionPointToStart(root->getBody());
  auto scope=b.create<CircuitOp>(circuit.getLoc(),b.getStringAttr("GGGroundTestBridge"));
  auto expected=buildGroundTestBank(scope,bank.getConventionAttr());
  if(failed(verify(*root))||!haveEquivalentFIRRTLModuleDefinitions(bank,expected))
    return reject("GroundTest helper differs from its complete source-derived implementation");
  return success();
}

LogicalResult goldengate::addGroundTestBridge(CircuitOp circuit,
                                             StringRef inputName,
                                             std::string &error) {
  constexpr StringLiteral helperName="GGGroundTestBridge";
  constexpr StringLiteral wrapperName="GGGroundTestBridgeWrapper";
  constexpr StringLiteral mcrName="groundTestBridge_mcr";
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(circuit.getName()!=inputName)
    return reject("GroundTest bridge requires the selected pre-LoadMem boundary");
  FModuleOp inner;
  for(auto m:circuit.getOps<FModuleLike>()) {
    if(m.getModuleName()==helperName||m.getModuleName()==wrapperName)
      return reject("GroundTest helper or wrapper already exists");
    if(m.getModuleName()==inputName)inner=dyn_cast<FModuleOp>(m.getOperation());
  }
  auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if(!inner||!raw)return reject("GroundTest bridge needs a top and retained annotations");
  DictionaryAttr bridge,channel;unsigned bridgeIndex=0,channelIndex=0;
  for(auto [i,attr]:llvm::enumerate(raw)) {
    Annotation a(attr);
    if(a.isClass(AnnotationClasses::BridgeIO)&&a.getMember<StringAttr>("widgetClass")==
        "firechip.goldengateimplementations.GroundTestBridgeModule") {
      if(bridge)return reject("multiple GroundTest constructors require independent bridge banks");
      bridge=cast<DictionaryAttr>(attr);bridgeIndex=i;
    }
  }
  auto mapping=bridge?bridge.getAs<DictionaryAttr>("channelMapping"):DictionaryAttr();
  auto name=mapping?mapping.getAs<StringAttr>("success"):StringAttr();
  if(!bridge||bridge.get("widgetConstructorKey")||!mapping||mapping.size()!=1||!name)
    return reject("GroundTest requires its argument-free constructor and one success channel");
  for(auto [i,attr]:llvm::enumerate(raw)) {
    Annotation a(attr);
    if(a.isClass(AnnotationClasses::ChannelConnection)&&a.getMember<StringAttr>("globalName")==name) {
      if(channel)return reject("duplicate GroundTest success channel");
      channel=cast<DictionaryAttr>(attr);channelIndex=i;
    }
  }
  auto info=channel?channel.getAs<DictionaryAttr>("channelInfo"):DictionaryAttr();
  auto latency=info?info.getAs<IntegerAttr>("latency"):IntegerAttr();
  auto sources=channel?channel.getAs<ArrayAttr>("sources"):ArrayAttr();
  auto sinks=channel?channel.getAs<ArrayAttr>("sinks"):ArrayAttr();
  if(!info||info.getAs<StringAttr>("class")!=AnnotationClasses::PipeChannel||
      !latency||latency.getInt()!=1||!sources||sources.size()!=1||
      (sinks&&!sinks.empty())||!channel.get("clock"))
    return reject("GroundTest needs a single latency-one boundary success PipeChannel");
  auto spelling=dyn_cast<StringAttr>(sources[0]);
  auto target=spelling?resolveAnnotationTarget(circuit,spelling.getValue(),error):std::nullopt;
  if(!target||target->module!=inner||!target->port)
    return reject("GroundTest success must resolve to the active top port");
  unsigned successPort=*target->port;
  auto *ctx=circuit.getContext();OpBuilder b(ctx);auto loc=circuit.getLoc();
  auto u=[&](unsigned width){return UIntType::get(ctx,width,false);};auto bit=u(1);
  auto token=BundleType::get(ctx,{{b.getStringAttr("ready"),true,bit},
      {b.getStringAttr("valid"),false,bit},{b.getStringAttr("bits"),false,bit}});
  auto bitsIndex=token.getElementIndex("bits");
  if(inner.getPortType(successPort)!=token||inner.getPortDirection(successPort)!=Direction::Out||
      target->fieldID!=token.getFieldID(*bitsIndex))
    return reject("GroundTest success must be a Decoupled Bool output payload");
  std::optional<unsigned> clock,reset;
  for(auto [i,p]:llvm::enumerate(inner.getPorts())) {
    if(p.name==mcrName)return reject("GroundTest MCR boundary already exists");
    if(p.name=="hostClock"&&p.type==ClockType::get(ctx)&&p.direction==Direction::In)clock=i;
    if(p.name=="hostReset"&&p.type==bit&&p.direction==Direction::In)reset=i;
  }
  if(!clock||!reset)return reject("GroundTest needs host clock and synchronous reset");
  bool used=false;circuit.walk([&](InstanceOp i){used|=i.getModuleName()==inner.getName();});
  if(used)return reject("GroundTest requires an uninstantiated top");

  // All checks precede the first IR mutation.
  auto helper=buildGroundTestBank(circuit,inner.getConventionAttr());
  auto mcr=helper.getPortType(3);
  auto field=[&](Value v,StringRef n)->Value{return b.create<SubfieldOp>(loc,v,n);};
  auto con=[&](Value d,Value v){b.create<StrictConnectOp>(loc,d,v);};

  SmallVector<PortInfo> ports;SmallVector<unsigned> copied;
  for(auto [i,p]:llvm::enumerate(inner.getPorts()))if(i!=successPort){copied.push_back(i);ports.push_back(p);}
  ports.push_back({b.getStringAttr(mcrName),mcr,Direction::Out});
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper=b.create<FModuleOp>(loc,b.getStringAttr(wrapperName),inner.getConventionAttr(),ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim=b.create<InstanceOp>(loc,inner,"sim");
  auto widget=b.create<InstanceOp>(loc,helper,"GroundTestBridgeModule_0");
  for(auto [out,i]:llvm::enumerate(copied)) {
    Value external=wrapper.getArgument(out);
    if(i==*clock)con(widget.getResult(0),external);
    if(i==*reset)con(widget.getResult(1),external);
    b.create<ConnectOp>(loc,ports[out].direction==Direction::In?sim.getResult(i):external,
                           ports[out].direction==Direction::In?external:sim.getResult(i));
  }
  b.create<ConnectOp>(loc,field(widget.getResult(2),"success"),sim.getResult(successPort));
  b.create<ConnectOp>(loc,wrapper.getBodyBlock()->getArguments().back(),widget.getResult(3));
  std::string oldPrefix="~"+circuit.getName().str(),newPrefix="~"+wrapperName.str();
  std::string modulePrefix="|"+inner.getName().str()+">";
  std::function<Attribute(Attribute)> retarget=[&](Attribute attr)->Attribute {
    if(auto s=dyn_cast<StringAttr>(attr)) {
      auto value=s.getValue();if(value==oldPrefix)return b.getStringAttr(newPrefix);
      if(!value.consume_front(oldPrefix+"|"))return attr;
      std::string suffix="|"+value.str();StringRef ref(suffix);
      if(ref.consume_front(modulePrefix)) {
        auto local=ref.take_front(ref.find_first_of(".["));
        for(unsigned i:copied)if(local==inner.getPortName(i)) {
          suffix.replace(0,modulePrefix.size(),"|"+wrapperName.str()+">");break;
        }
      }
      return b.getStringAttr(newPrefix+suffix);
    }
    if(auto a=dyn_cast<ArrayAttr>(attr)){SmallVector<Attribute> values;for(auto v:a)values.push_back(retarget(v));return b.getArrayAttr(values);}
    if(auto d=dyn_cast<DictionaryAttr>(attr)){NamedAttrList values;for(auto v:d)values.set(v.getName(),isRetainedAnnotationLiteral(v.getName().getValue())?v.getValue():retarget(v.getValue()));return values.getDictionary(ctx);}
    return attr;
  };
  SmallVector<Attribute> annotations;for(auto a:raw)annotations.push_back(retarget(a));
  NamedAttrList nextBridge(cast<DictionaryAttr>(annotations[bridgeIndex]));
  nextBridge.set("target",b.getStringAttr(newPrefix+"|"+helperName.str()+">hPort"));
  annotations[bridgeIndex]=nextBridge.getDictionary(ctx);
  NamedAttrList nextChannel(cast<DictionaryAttr>(annotations[channelIndex]));
  nextChannel.set("sinks",b.getArrayAttr({b.getStringAttr(newPrefix+"|"+helperName.str()+">hPort.success.bits")}));
  annotations[channelIndex]=nextChannel.getDictionary(ctx);
  circuit->setAttr("rawAnnotations",b.getArrayAttr(annotations));circuit.setName(wrapperName);
  return mlir::success();
}
