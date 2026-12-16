// See LICENSE for license details.
#pragma once
#include "goldengate/PeekPokeMultiPortBank.h"
#include "goldengate/RegisterBankAXIAdapter.h"
#include "goldengate/TargetUtils.h"
#include "FIRRTLDriverRoutes.h"
#include "llvm/Support/MathExtras.h"
namespace {
mlir::LogicalResult appendMultiPortPeekPokeHeader(circt::firrtl::CircuitOp circuit,
    circt::firrtl::FModuleOp engine,circt::firrtl::FModuleOp bank,circt::firrtl::FModuleOp queue,
    mlir::DictionaryAttr output,unsigned outputIndex,mlir::StringAttr previous,
    uint64_t base,uint64_t size,unsigned widgetIndex,unsigned addressBits,bool allocated,std::string &error) {
  using namespace mlir;using namespace circt::firrtl;using namespace goldengate;using namespace goldengate::detail;
  auto reject=[&](StringRef text){error=text.str();return failure();};
  PeekPokeLayout layout;
  if(failed(validateMultiPortPeekPoke(circuit,engine,bank,queue,layout,error)))return failure();
  uint64_t bytes=uint64_t(layout.words)*4;
  if(size!=llvm::PowerOf2Ceil(bytes))return reject("PeekPoke allocation differs from its source register aperture");
  DriverRoutes routes(circuit);auto adapter=routes.find("GGPeekPokeMCRFile");
  // CPU headers consume the physical F1Shim clock/reset boundary; allocated
  // FPGA-managed headers consume the earlier hostClock/hostReset boundary.
  auto clocks=[&](FModuleOp module) {
    return routes.clocks(module,allocated?"hostClock":"clock",allocated?"hostReset":"reset");
  };
  if(!adapter||adapter.getNumPorts()!=4||!clocks(engine)||!clocks(bank)||
      !clocks(queue)||!clocks(adapter))return reject("PeekPoke modules need unique live paths and complete host clocks/resets");
  if(!routes.decoded(adapter.getArgument(3),bank.getArgument(3)))
    return reject("PeekPoke transport does not forward every decoded bank lane");
  bool controls=true;
  routes.flatten(engine.getPortType(3),getFieldRefFromValue(bank.getArgument(2)),getFieldRefFromValue(engine.getArgument(3)),false,
      [&](circt::FieldRef d,circt::FieldRef s){controls&=routes.trace(d,s);});
  if(!controls)return reject("PeekPoke bank and cycle engine controls are not completely connected");
  auto member=[](Type t,StringRef name)->Type {
    auto bundle=dyn_cast<BundleType>(t);auto field=bundle?bundle.getElement(name):std::nullopt;
    return field?field->type:Type{};
  };
  auto aw=member(member(adapter.getPortType(2),"aw"),"bits");
  auto addr=dyn_cast_or_null<UIntType>(member(aw,"addr")),id=dyn_cast_or_null<UIntType>(member(aw,"id"));
  if(!addr||!id||!addr.getWidth()||!id.getWidth()||*addr.getWidth()!=addressBits||!*id.getWidth())
    return reject("PeekPoke transport geometry differs from the allocated control bus");
  // Rebuild the complete actual MCRFile, including independent channel state.
  auto *ctx=circuit.getContext();OpBuilder builder(ctx);OwningOpRef<ModuleOp> reference=ModuleOp::create(circuit.getLoc());
  builder.setInsertionPointToStart(reference->getBody());
  auto scope=builder.create<CircuitOp>(circuit.getLoc(),builder.getStringAttr("PeekPokeTransportReference"));
  scope->setAttr("rawAnnotations",builder.getArrayAttr({}));builder.setInsertionPointToEnd(scope.getBodyBlock());
  auto expected=buildRegisterBankAXIAdapter(scope,layout.words,addressBits,*id.getWidth(),"GGPeekPokeMCRFile");
  if(!expected||!haveEquivalentFIRRTLModuleDefinitions(adapter,expected))return reject("PeekPoke MCRFile differs from its complete source-derived definition");
  if(!allocated) {
    auto writes=routes.find("GGControlWidgetWriteWrapper"),reads=routes.find("GGControlReadDispatchWrapper");FModuleOp source;
    if(writes)for(auto instance:writes.getOps<InstanceOp>())if(instance.getName()=="sim")source=routes.find(instance.getModuleName());
    if(!source||!routes.input(source,"peekPokeBridge_ctrl",adapter,2))return reject("PeekPoke control lane does not reach its actual MCRFile");
    auto bindings=writes->getAttrOfType<ArrayAttr>("goldengate.controlWriteBindings");IntegerAttr slave;
    if(bindings)for(auto attr:bindings)if(auto row=dyn_cast<DictionaryAttr>(attr)) {
      auto port=row.getAs<StringAttr>("port");
      if(port&&port=="peekPokeBridge_ctrl")slave=row.getAs<IntegerAttr>("slave");
    }
    auto writeDispatch=routes.find("GGControlWriteDispatch"),readDispatch=routes.find("GGControlReadDispatch");
    if(!slave||slave.getInt()<0||!writeDispatch||!readDispatch||!reads)return reject("PeekPoke needs its allocated read and write dispatchers");
    auto ref=[&](FModuleOp owner,unsigned port,StringRef path)->circt::FieldRef {
      if(!owner||port>=owner.getNumPorts())return {};
      auto result=getFieldRefFromValue(owner.getArgument(port));Type type=owner.getPortType(port);
      while(!path.empty()) {
        auto [name,rest]=path.split('.');auto bundle=dyn_cast<BundleType>(type);
        auto index=bundle?bundle.getElementIndex(name):std::nullopt;if(!index)return {};
        result=result.getSubField(bundle.getFieldID(*index));type=bundle.getElementType(*index);path=rest;
      }
      return result;
    };
    auto argument=[&](FModuleOp owner,StringRef name)->circt::FieldRef {
      auto index=routes.port(owner,name);return index?getFieldRefFromValue(owner.getArgument(*index)):circt::FieldRef{};
    };
    bool complete=true;auto lane=[&](circt::FieldRef dest,circt::FieldRef src){complete &= bool(dest)&&bool(src)&&routes.trace(dest,src);};
    std::string prefix="slave_"+std::to_string(slave.getInt())+"_";
    for(StringRef channel:{"aw","w"}) {
      auto token=cast<BundleType>(member(adapter.getPortType(2),channel));
      auto bits=cast<BundleType>(member(token,"bits"));
      lane(argument(writeDispatch,prefix+channel.str()+"_ready"),ref(adapter,2,channel.str()+".ready"));
      lane(ref(adapter,2,channel.str()+".valid"),argument(writeDispatch,prefix+channel.str()+"_valid"));
      for(auto field:bits.getElements()) {
        auto name=field.name.getValue();bool dispatched=channel=="aw"?(name=="addr"||name=="len"||name=="id"):(name=="data"||name=="last");
        auto owner=dispatched?writeDispatch:writes;
        auto expected=(dispatched?prefix:"ctrl_write_dispatch_master_")+channel.str()+"_bits_"+name.str();
        lane(ref(adapter,2,channel.str()+".bits."+name.str()),argument(owner,expected));
      }
    }
    auto ar=routes.port(readDispatch,prefix+"ar"),remaining=routes.port(reads,"peekPokeBridge_ctrl");
    if(!ar||!remaining)return reject("PeekPoke dispatch lane is missing");
    auto arType=member(adapter.getPortType(2),"ar");
    if(readDispatch.getPortType(*ar)!=arType)return reject("PeekPoke AR dispatch geometry differs from its MCRFile");
    routes.flatten(arType,ref(adapter,2,"ar"),getFieldRefFromValue(readDispatch.getArgument(*ar)),false,lane);
    for(StringRef channel:{"b","r"}) {
      auto type=member(adapter.getPortType(2),channel);
      if(member(reads.getPortType(*remaining),channel)!=type)return reject("PeekPoke response geometry differs from its MCRFile");
      routes.flatten(type,ref(adapter,2,channel),ref(reads,*remaining,channel),true,lane);
    }
    if(!complete)return reject("PeekPoke allocated request or response lanes are disconnected or cross-wired");
  }
  auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations");DictionaryAttr bridge;
  for(auto attr:raw)if(auto row=dyn_cast<DictionaryAttr>(attr)) {
    auto cls=row.getAs<StringAttr>("class"),widget=row.getAs<StringAttr>("widgetClass");
    if(cls&&cls==AnnotationClasses::BridgeIO&&widget&&widget=="midas.widgets.PeekPokeBridgeModule") {
      if(bridge)return reject("PeekPoke retained constructor is ambiguous");bridge=row;
    }
  }
  auto target=bridge?bridge.getAs<StringAttr>("target"):StringAttr{};
  auto resolved=target?resolveAnnotationTarget(circuit,target.getValue(),error):std::nullopt;
  auto mapping=bridge?bridge.getAs<DictionaryAttr>("channelMapping"):DictionaryAttr{};
  if(!bridge||bridge.getAs<DictionaryAttr>("widgetConstructorKey")!=layout.key||!resolved||resolved->module!=engine||
      resolved->port!=2||resolved->fieldID!=0||!mapping||mapping.size()!=layout.fields.size())
    return reject("PeekPoke retained constructor does not identify this complete producer");
  auto hPort=cast<BundleType>(engine.getPortType(2));StringAttr clock;
  for(auto &entry:layout.fields) {
    auto global=mapping.getAs<StringAttr>(entry.name);DictionaryAttr channel;
    if(!global)return reject("PeekPoke constructor channel mapping is incomplete");
    for(auto attr:raw)if(auto row=dyn_cast<DictionaryAttr>(attr)) {
      auto cls=row.getAs<StringAttr>("class");
      if(cls&&cls==AnnotationClasses::ChannelConnection&&row.getAs<StringAttr>("globalName")==global) {
        if(channel)return reject("PeekPoke channel identity is ambiguous");channel=row;
      }
    }
    auto info=channel?channel.getAs<DictionaryAttr>("channelInfo"):DictionaryAttr{};
    auto cls=info?info.getAs<StringAttr>("class"):StringAttr{};
    auto latency=info?info.getAs<IntegerAttr>("latency"):IntegerAttr{};
    auto from=channel?channel.getAs<ArrayAttr>("sources"):ArrayAttr{},to=channel?channel.getAs<ArrayAttr>("sinks"):ArrayAttr{};
    auto channelClock=channel?channel.getAs<StringAttr>("clock"):StringAttr{};
    if(!cls||cls!=AnnotationClasses::PipeChannel||!latency||latency.getInt()!=0||!from||from.size()!=1||
        !to||to.size()!=1||!channelClock||(clock&&clock!=channelClock))return reject("PeekPoke needs its complete bound zero-latency channel and clock");
    clock=channelClock;
    auto a=dyn_cast<StringAttr>(from[0]),z=dyn_cast<StringAttr>(to[0]);
    auto source=a?resolveAnnotationTarget(circuit,a.getValue(),error):std::nullopt;
    auto sink=z?resolveAnnotationTarget(circuit,z.getValue(),error):std::nullopt;
    if(!source||!sink)return reject("PeekPoke channel endpoints must resolve");
    auto &own=entry.input?source:sink;auto &peer=entry.input?sink:source;
    auto index=hPort.getElementIndex(entry.name);auto token=peekPokeToken(ctx,entry.type(ctx));
    uint64_t fid=hPort.getFieldID(*index)+token.getFieldID(*token.getElementIndex("bits"));
    auto peerModule=dyn_cast<FModuleOp>(peer->module.getOperation());
    if(own->module!=engine||own->port!=2||own->fieldID!=fid||!peerModule||!peer->port||
        peerModule.getPortType(*peer->port)!=token||peerModule.getPortDirection(*peer->port)!=(entry.input?Direction::In:Direction::Out)||
        peer->fieldID!=token.getFieldID(*token.getElementIndex("bits")))return reject("PeekPoke channel payload differs from its constructor or direction");
    auto ownRef=getFieldRefFromValue(engine.getArgument(2)).getSubField(hPort.getFieldID(*index));
    auto peerRef=getFieldRefFromValue(peerModule.getArgument(*peer->port));bool valid=true;
    routes.flatten(token,entry.input?peerRef:ownRef,entry.input?ownRef:peerRef,false,
        [&](circt::FieldRef d,circt::FieldRef s){valid&=routes.trace(d,s);});
    if(!valid)return reject("PeekPoke token payload, valid or ready forwarding differs from its channel metadata");
  }
  if(!clock||!isScalarClockAnnotationTarget(circuit,clock.getValue()))
    return reject("PeekPoke target clock must resolve to its scalar clock port or declaration");
  std::string snippet;llvm::raw_string_ostream out(snippet);
  out<<"\n#ifdef GET_INCLUDES\n#include \"bridges/peek_poke.h\"\n#endif // GET_INCLUDES\n#ifdef GET_SUBSTRUCT_CHECKS\n";
  const char *fields[]{"STEP","DONE","PRECISE_PEEKABLE"};unsigned slots[]{3,4,layout.words-1};
  for(unsigned i=0;i<3;++i)out<<"static_assert(offsetof(PEEKPOKEBRIDGEMODULE_struct, "<<fields[i]<<") == "<<i<<" * sizeof(uint64_t), \"invalid "<<fields[i]<<"\");\n";
  out<<"static_assert(sizeof(PEEKPOKEBRIDGEMODULE_struct) == 3 * sizeof(uint64_t), \"invalid structure\");\n#endif\n#ifdef GET_BRIDGE_CONSTRUCTOR\nregistry.add_widget(new peek_poke_t(\n  simif,\nPEEKPOKEBRIDGEMODULE_struct{\n";
  for(unsigned i=0;i<3;++i)out<<"    ."<<fields[i]<<" = "<<base+4ULL*slots[i]<<",\n";
  out<<"},\n  "<<widgetIndex<<",\n  args,\n";
  auto quote=[&](StringRef name) {
    out<<'"';for(unsigned char c:name) {
      if(c=='"'||c=='\\')out<<'\\'<<char(c);
      else if(c>=32&&c<127)out<<char(c);
      else out<<'\\'<<char('0'+(c>>6))<<char('0'+((c>>3)&7))<<char('0'+(c&7));
    }out<<'"';
  };
  for(bool input:{true,false}) {
    out<<"  peek_poke_t::PortMap{";bool comma=false;
    for(auto &entry:layout.fields)if(entry.input==input) {
      if(comma)out<<",";comma=true;out<<"{";quote(entry.name);
      out<<", peek_poke_t::Port{.address = "<<base+4ULL*entry.word<<"ULL, .chunks = "<<entry.chunks<<"}}";
    }
    out<<"}"<<(input?",\n":"\n");
  }
  out<<"));\n#endif // GET_BRIDGE_CONSTRUCTOR\n";out.flush();
  NamedAttrList updated(output);updated.set("body",builder.getStringAttr(previous.getValue().str()+snippet));
  updated.set("goldengate.peekPokeHeader",builder.getBoolAttr(true));SmallVector<Attribute> annotations(raw.begin(),raw.end());
  annotations[outputIndex]=updated.getDictionary(ctx);circuit->setAttr("rawAnnotations",builder.getArrayAttr(annotations));return success();
}
} // namespace
