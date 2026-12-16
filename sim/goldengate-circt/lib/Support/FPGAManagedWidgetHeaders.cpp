// See LICENSE for license details.
#include "goldengate/FPGAManagedWidgetHeaders.h"
#include "AllocatedWidgetHeaderControl.h"
#include "FIRRTLDriverRoutes.h"
#include "AllocatedMemoryInterface.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/GroundTestBridge.h"
#include "goldengate/FIRRTLModuleEquivalence.h"
#include "goldengate/FPGAManagedControl.h"
#include "goldengate/FPGAManagedControlRouting.h"
#include "goldengate/FPGAManagedStreamEngine.h"
#include "goldengate/RegisterBankAXI.h"
#include "goldengate/UARTSerialEngine.h"
#include "goldengate/TargetUtils.h"
#include "goldengate/HostMemoryPort.h"
#include "goldengate/TSITokenEngine.h"
#include "goldengate/DMIBridge.h"
#include "goldengate/FASEDModels.h"
#include "goldengate/FASEDModelStage.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Verifier.h"
#include <set>
using namespace mlir;
using namespace circt::firrtl;
namespace {
using Kind=goldengate::FPGAManagedWidgetHeaderKind;
using Routes=goldengate::detail::DriverRoutes;
using Ref=circt::FieldRef;
struct Plan { std::string widget,port,bank,adapter; std::string decoded = "mcr"; };
Ref field(Ref value,Type type,StringRef name) {
  auto bundle=dyn_cast<BundleType>(type);
  auto index=bundle?bundle.getElementIndex(name):std::nullopt;
  return index?value.getSubField(bundle.getFieldID(*index)):Ref{};
}
LogicalResult canonicalTransport(CircuitOp c,FModuleOp adapter,unsigned words,
    unsigned addressBits,unsigned idBits,std::string &error) {
  if(adapter.getNumPorts()!=4) {error="FPGA widget MCR transport needs four implemented ports";return failure();}
  auto *ctx=c.getContext();OpBuilder b(ctx);OwningOpRef<ModuleOp> root=ModuleOp::create(c.getLoc());
  b.setInsertionPointToStart(root->getBody());auto scope=b.create<CircuitOp>(c.getLoc(),b.getStringAttr("DriverControlSeed"));
  scope->setAttr("rawAnnotations",b.getArrayAttr({}));b.setInsertionPointToEnd(scope.getBodyBlock());
  SmallVector<PortInfo> ports{{b.getStringAttr("hostClock"),ClockType::get(ctx),Direction::In},
      {b.getStringAttr("hostReset"),UIntType::get(ctx,1),Direction::In},
      {b.getStringAttr("mcr"),adapter.getPortType(3),Direction::Out}};
  auto bank=b.create<FModuleOp>(c.getLoc(),b.getStringAttr("DriverControlSeed"),ConventionAttr::get(ctx,Convention::Internal),ports);
  SmallVector<Attribute> rows(words,b.getDictionaryAttr({}));bank->setAttr("goldengate.mmioRegisters",b.getArrayAttr(rows));
  FModuleOp host;
  if(failed(goldengate::materializeRegisterBankAXI(scope,bank,addressBits,idBits,"DriverControlHost",adapter.getName(),host,error)))return failure();
  FModuleOp expected;for(auto m:scope.getOps<FModuleOp>())if(m.getName()==adapter.getName())expected=m;
  if(failed(verify(*root))||!expected||!goldengate::haveEquivalentFIRRTLModuleDefinitions(adapter,expected)) {
    error="FPGA widget MCR transport differs from its complete implemented definition";return failure();
  }
  return success();
}
bool loadmemDecoded(Routes &routes,FModuleOp adapter) {
  const char *owners[]{"GGLoadMemWriteMMIOWrapper","GGLoadMemWriteDataWrapper","GGLoadMemReadRequestWrapper","GGLoadMemReadDataWrapper"};
  const char *ports[]{"loadmemWrite_mcr","loadmemData_mcr","loadmemRead_mcr","loadmemReadData_mcr"};
  const unsigned groups[]{0,0,0,0,1,0,2,2,3};
  auto aggregate=adapter.getArgument(3);auto mcr=dyn_cast<BundleType>(aggregate.getType());if(!mcr)return false;
  for(unsigned word=0;word<9;++word) {
    auto owner=routes.find(owners[groups[word]]);auto port=routes.port(owner,ports[groups[word]]);
    if(!port||!routes.clocks(owner))return false;
    auto sparse=owner.getArgument(*port);auto type=dyn_cast<BundleType>(sparse.getType());if(!type)return false;
    for(StringRef group:{"read","write"}) {
      auto index=mcr.getElementIndex(group);if(!index)return false;
      auto vector=dyn_cast<FVectorType>(mcr.getElements()[*index].type);if(!vector||vector.getNumElements()!=9)return false;
      auto lhs=getFieldRefFromValue(aggregate).getSubField(mcr.getFieldID(*index)).getSubField(vector.getFieldID(word));
      auto rhs=field(getFieldRefFromValue(sparse),type,group.str()+"_"+std::to_string(word));if(!rhs)return false;
      bool ok=true;
      routes.flatten(vector.getElementType(),lhs,rhs,group=="write",[&](Ref d,Ref s){ok &= routes.trace(d,s);});
      if(!ok)return false;
    }
    auto left=field(getFieldRefFromValue(aggregate),mcr,"wstrb"),right=field(getFieldRefFromValue(sparse),type,"wstrb");
    if(!left||!right||!routes.trace(right,left))return false;
  }
  return true;
}

LogicalResult groundTestBinding(CircuitOp c,Routes &routes,FModuleOp bank,
    DictionaryAttr bridge,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(!bridge||bridge.get("widgetConstructorKey"))return reject("GroundTest header needs its argument-free retained constructor");
  if(failed(goldengate::validateGroundTestBridgeDefinition(c,bank,error)))return failure();
  auto mapping=bridge.getAs<DictionaryAttr>("channelMapping");
  auto global=mapping?mapping.getAs<StringAttr>("success"):StringAttr{};
  if(!global||mapping.size()!=1)return reject("GroundTest header needs its exact success channel mapping");
  DictionaryAttr channel;
  for(auto attr:c->getAttrOfType<ArrayAttr>("rawAnnotations"))if(auto row=dyn_cast<DictionaryAttr>(attr))
    if(row.getAs<StringAttr>("class")==goldengate::AnnotationClasses::ChannelConnection&&
        row.getAs<StringAttr>("globalName")==global) {
      if(channel)return reject("GroundTest header success channel is ambiguous");channel=row;
    }
  auto info=channel?channel.getAs<DictionaryAttr>("channelInfo"):DictionaryAttr{};
  auto latency=info?info.getAs<IntegerAttr>("latency"):IntegerAttr{};
  auto kind=info?info.getAs<StringAttr>("class"):StringAttr{};
  auto sources=channel?channel.getAs<ArrayAttr>("sources"):ArrayAttr{};
  auto sinks=channel?channel.getAs<ArrayAttr>("sinks"):ArrayAttr{};
  if(!kind||kind!=goldengate::AnnotationClasses::PipeChannel||
      !latency||latency.getInt()!=1||!sources||sources.size()!=1||!sinks||sinks.size()!=1||!channel.get("clock"))
    return reject("GroundTest header requires the complete bound latency-one success channel");
  auto source=dyn_cast<StringAttr>(sources[0]),sink=dyn_cast<StringAttr>(sinks[0]);
  auto from=source?goldengate::resolveAnnotationTarget(c,source.getValue(),error):std::nullopt;
  auto to=sink?goldengate::resolveAnnotationTarget(c,sink.getValue(),error):std::nullopt;
  auto owner=from?dyn_cast<FModuleOp>(from->module.getOperation()):FModuleOp{};
  auto token=owner&&from->port?dyn_cast<BundleType>(owner.getPortType(*from->port)):BundleType{};
  auto bag=dyn_cast<BundleType>(bank.getPortType(2));
  auto successIndex=bag?bag.getElementIndex("success"):std::nullopt;
  auto bits=token?token.getElementIndex("bits"):std::nullopt;
  if(!owner||!from->port||!successIndex||!bits||bag.getElements()[*successIndex].type!=token||
      owner.getPortDirection(*from->port)!=Direction::Out||from->fieldID!=token.getFieldID(*bits)||
      !to||to->module.getOperation()!=bank.getOperation()||to->port!=2||
      to->fieldID!=bag.getFieldID(*successIndex)+token.getFieldID(*bits))
    return reject("GroundTest header source/sink targets differ from the actual native token ports");
  auto dest=getFieldRefFromValue(bank.getArgument(2)).getSubField(bag.getFieldID(*successIndex));
  auto src=getFieldRefFromValue(owner.getArgument(*from->port));bool bound=true;
  routes.flatten(token,dest,src,false,[&](Ref d,Ref s){bound &= routes.trace(d,s);});
  if(!bound)return reject("GroundTest header success payload or handshake wiring differs from its bound channel");
  return success();
}

} // namespace
LogicalResult goldengate::prepareFPGAManagedWidgetHeaders(CircuitOp c,
    FModuleOp wrapper,FModuleOp engine,ArrayRef<Kind> selected,
    std::string &header,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(selected.empty())return reject("FPGA widget headers need an explicit nonempty bridge selection");
  if(!c||!wrapper)return reject("FPGA widget headers need a circuit and control wrapper");
  auto annotations=c->getAttrOfType<ArrayAttr>("rawAnnotations");
  if(!annotations)return reject("FPGA widget headers need retained annotations");
  for(auto attr:annotations) {
    auto row=dyn_cast<DictionaryAttr>(attr);
    auto cls=row?row.getAs<StringAttr>("class"):StringAttr{};
    if(!cls)return reject("FPGA widget headers need well-formed annotation classes");
    if(cls.getValue()==AnnotationClasses::OutputFile &&
        (!row.getAs<StringAttr>("fileSuffix")||!row.getAs<StringAttr>("body")))
      return reject("FPGA widget output annotations need string suffixes and bodies");
  }
  FPGAManagedControlRouterOptions geometry;
  SmallVector<ControlMMIOWidget> widgets;SmallVector<ControlMMIORegion> regions;
  if(failed(validateFPGAManagedPlatformControl(c,wrapper,engine,geometry,widgets,regions,error)))return failure();
  Routes routes(c);auto info=wrapper->getAttrOfType<DictionaryAttr>("goldengate.fpgaManagedControlRouting");
  auto source=routes.find(info.getAs<StringAttr>("sourceModule").getValue());
  auto bindings=info.getAs<ArrayAttr>("bindings");
  std::set<Kind> unique;SmallVector<Plan> plans;bool tsiNeedsLoadMem=false;
  for(auto kind:selected) {
    if(!unique.insert(kind).second)return reject("FPGA widget driver selection contains a duplicate bridge kind");
    switch(kind) {
    case Kind::SimulationMaster:plans.push_back({"SimulationMaster_0","simulationMaster_ctrl","GGSimulationMasterBank","GGSimulationMasterMCRFile"});break;
    case Kind::ClockBridge:plans.push_back({"ClockBridgeModule_0","clockBridge_ctrl","GGSingleClockBridge","GGClockBridgeMCRFile"});break;
    case Kind::ResetPulse:plans.push_back({"ResetPulseBridgeModule_0","resetBridge_ctrl","GGResetPulseBridge","GGResetPulseBridgeMCRFile"});break;
    case Kind::UART: {
      unsigned count;if(failed(getUARTBridgeCount(c,count,error)))return failure();
      if(!count)return reject("FPGA UART headers need enabled retained constructors");
      for(unsigned i=0;i<count;++i)plans.push_back({"UARTBridgeModule_"+std::to_string(i),indexedUARTName("uartBridge_ctrl",i),indexedUARTName("GGUARTMMIOBank",i),indexedUARTName("GGUARTMCRFile",i)});
      break;
    }
    case Kind::PeekPoke:plans.push_back({"PeekPokeBridgeModule_0","peekPokeBridge_ctrl","GGPeekPokeMMIOBank","GGPeekPokeMCRFile"});break;
    case Kind::GroundTest:plans.push_back({"GroundTestBridgeModule_0","groundTestBridge_ctrl","GGGroundTestBridge","GGGroundTestMCRFile"});break;
    case Kind::BlockDev:plans.push_back({"BlockDevBridgeModule_0","blockdevBridge_ctrl","GGBlockDevMMIOBank","GGBlockDevMCRFile"});break;
    case Kind::LoadMem:plans.push_back({"LoadMemWidget_0","loadmem_ctrl","GGLoadMemWriteMMIOBank","GGLoadMemMCRFile"});break;
    case Kind::TSI: {
      unsigned count;if(failed(getTSIBridgeCount(c,count,error)))return failure();
      if(!count)return reject("FPGA TSI headers need enabled retained constructors");
      for(unsigned i=0;i<count;++i)plans.push_back({"TSIBridgeModule_"+std::to_string(i),indexedTSIName("tsiBridge_ctrl",i),indexedTSIName("GGTSIMMIOBank",i),indexedTSIName("GGTSIMCRFile",i)});
      break;
    }
    case Kind::DMI: {
      unsigned count;if(failed(getDMIBridgeCount(c,count,error)))return failure();
      if(!count)return reject("FPGA DMI headers need retained constructors");
      for(unsigned i=0;i<count;++i)plans.push_back({"DMIBridgeModule_"+std::to_string(i),indexedDMIName("dmiBridge_ctrl",i),indexedDMIName("GGDMIBridge",i),indexedDMIName("GGDMIMCRFile",i)});
      tsiNeedsLoadMem=true;
      break;
    }
    case Kind::FASED: {
      unsigned count;if(failed(getFASEDModelCount(c,count,error)))return failure();
      for(unsigned i=0;i<count;++i) {
        FASEDModelStage stage(i,count,false,false,"","FASEDMMIOWrapper");
        plans.push_back({"FASEDMemoryTimingModel_"+std::to_string(i),indexedFASEDName("fasedBridge_ctrl",i),stage.wrapper,indexedFASEDName("GGFASEDMCRFile",i),indexedFASEDName("fasedBridge_mcr",i)});
      }
      break;
    }
    default:return reject("unsupported FPGA widget header kind");
    }
  }
  for(auto &plan:plans) {
    auto bank=routes.find(plan.bank),adapter=routes.find(plan.adapter);
    SmallVector<InstanceOp> bankPath,adapterPath;
    if(!bank||!adapter||!routes.path(bank,bankPath)||bankPath.empty()||!routes.path(adapter,adapterPath)||adapterPath.empty()||!routes.clocks(bank)||!routes.clocks(adapter))
      return reject("FPGA widget headers need unique live bank/adapter paths and unchanged host clocks/resets");
    if(plan.widget!="SimulationMaster_0"&&plan.widget!="LoadMemWidget_0") {
      StringRef identity(plan.widget);auto split=identity.rsplit('_');unsigned index;
      if(split.second.getAsInteger(10,index))return reject("FPGA widget identity has no constructor ordinal");
      DictionaryAttr bridge;unsigned ordinal=0;
      for(auto attr:c->getAttrOfType<ArrayAttr>("rawAnnotations"))if(auto row=dyn_cast<DictionaryAttr>(attr)) {
        auto cls=row.getAs<StringAttr>("widgetClass");
        if(row.getAs<StringAttr>("class")==AnnotationClasses::BridgeIO&&cls&&cls.getValue().rsplit('.').second==split.first&&ordinal++==index)bridge=row;
      }
      std::string producerName=plan.bank;
      if(split.first=="UARTBridgeModule")producerName=indexedUARTName("GGUARTSerialEngine",index);
      if(split.first=="PeekPokeBridgeModule")producerName="GGPeekPokeCycleEngine";
      if(split.first=="BlockDevBridgeModule")producerName="GGBlockDevTokenEngine";
      if(split.first=="TSIBridgeModule")producerName=indexedTSIName("GGTSITokenEngine",index);
      if(split.first=="DMIBridgeModule")producerName=indexedDMIName("GGDMIBridge",index);
      if(split.first=="FASEDMemoryTimingModel")producerName=indexedFASEDName("GGFASEDTokenEngine",index);
      auto producer=routes.find(producerName);auto key=bridge?bridge.getAs<DictionaryAttr>("widgetConstructorKey"):DictionaryAttr{};
      auto target=bridge?bridge.getAs<StringAttr>("target"):StringAttr{};
      bool ground=split.first=="GroundTestBridgeModule";
      if(!producer||!target||!routes.clocks(producer)||
          (!ground&&(!key||producer->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor")!=key)))
        return reject("FPGA widget producer differs from its retained constructor or host clocks");
      if(ground&&failed(groundTestBinding(c,routes,producer,bridge,error)))return failure();
      if(split.first=="TSIBridgeModule") {
        bool memory;if(failed(getTSIMemoryMode(key,memory,error)))return failure();tsiNeedsLoadMem|=memory;
      }
      auto resolved=resolveAnnotationTarget(c,target.getValue(),error);
      if(!resolved||resolved->module.getOperation()!=producer.getOperation()||resolved->port!=2||resolved->fieldID!=0)
        return reject("FPGA widget constructor target does not identify its own native producer");
    }
    auto region=llvm::find_if(regions,[&](auto r){return r.name==plan.widget;});
    auto widget=llvm::find_if(widgets,[&](auto w){return w.name==plan.widget;});
    if(region==regions.end()||widget==widgets.end()||!widget->registerCount||widget->registerCount>UINT32_MAX)return reject("FPGA widget driver identity has no allocated bank");
    if(failed(canonicalTransport(c,adapter,widget->registerCount,geometry.addressBits,geometry.idBits,error)))return failure();
    unsigned matches=0;
    for(auto attr:bindings) {
      auto row=cast<DictionaryAttr>(attr);if(row.getAs<StringAttr>("name")!=plan.widget)continue;
      if(row.getAs<StringAttr>("port")!=plan.port||row.getAs<IntegerAttr>("slave").getInt()!=region-regions.begin()||!routes.input(source,plan.port,adapter,2))
        return reject("FPGA allocated widget lane does not reach its own actual MCR transport");
      ++matches;
    }
    if(matches!=1)return reject("FPGA widget header needs exactly one allocated control route");
    if(plan.widget=="LoadMemWidget_0") {
      if(!loadmemDecoded(routes,adapter))return reject("FPGA LoadMem split decoded lanes differ from their actual nine-word owners");
    } else {
      auto mcr=routes.port(bank,plan.decoded);
      if(!mcr||bank.getPortDirection(*mcr)!=Direction::Out||!routes.decoded(adapter.getArgument(3),bank.getArgument(*mcr)))
        return reject("FPGA widget decoded register lanes do not reach their actual bank");
    }
  }
  if(tsiNeedsLoadMem&&!unique.count(Kind::LoadMem))return reject("FPGA TSI memory drivers require validated LoadMem collateral in the same selection");
  std::string memory;
  if(unique.count(Kind::LoadMem)&&failed(detail::validateAllocatedMemoryInterface(c,routes,memory,error)))return failure();
  OpBuilder b(c.getContext());SmallVector<Attribute> rows;
  for(auto [i,r]:llvm::enumerate(regions))rows.push_back(b.getDictionaryAttr({
      b.getNamedAttr("name",b.getStringAttr(r.name)),b.getNamedAttr("slave",b.getI64IntegerAttr(i)),
      b.getNamedAttr("start",b.getI64IntegerAttr(r.start)),b.getNamedAttr("size",b.getI64IntegerAttr(r.size))}));
  detail::AllocatedWidgetHeaderControl control{b.getArrayAttr(rows),bindings,geometry.addressBits,memory};
  // Bridge validators append only to a private annotation copy. Publish the
  // resulting string after every selected constructor and bank has passed.
  OwningOpRef<CircuitOp> candidate(cast<CircuitOp>(c->clone()));
  auto raw=(*candidate)->getAttrOfType<ArrayAttr>("rawAnnotations");DictionaryAttr output;unsigned outputIndex=0;
  for(auto [i,attr]:llvm::enumerate(raw))if(auto row=dyn_cast<DictionaryAttr>(attr))
    if(row.getAs<StringAttr>("class")==AnnotationClasses::OutputFile&&row.getAs<StringAttr>("fileSuffix")==".const.h") {
      if(output)return reject("FPGA widget headers need one unambiguous existing output annotation");output=row;outputIndex=i;
    }
  if(!output||!output.getAs<StringAttr>("body"))return reject("FPGA widget headers need one existing driver output body");
  // Preserve markers so repeated constructors reject as on the legacy path.
  NamedAttrList empty(output);empty.set("body",b.getStringAttr(""));SmallVector<Attribute> records(raw.begin(),raw.end());records[outputIndex]=empty.getDictionary(c.getContext());(*candidate)->setAttr("rawAnnotations",b.getArrayAttr(records));
  for(auto kind:selected) {
    LogicalResult result=failure();
    switch(kind) {
    case Kind::SimulationMaster:result=detail::prepareAllocatedSimulationMasterHeader(*candidate,control,error);break;
    case Kind::ClockBridge:result=detail::prepareAllocatedClockBridgeHeader(*candidate,control,error);break;
    case Kind::ResetPulse:result=detail::prepareAllocatedResetPulseHeader(*candidate,control,error);break;
    case Kind::UART:result=detail::prepareAllocatedUARTHeader(*candidate,control,error);break;
    case Kind::PeekPoke:result=detail::prepareAllocatedPeekPokeHeader(*candidate,control,error);break;
    case Kind::BlockDev:result=detail::prepareAllocatedBlockDevHeader(*candidate,control,error);break;
    case Kind::LoadMem:result=detail::prepareAllocatedLoadMemHeader(*candidate,control,error);break;
    case Kind::TSI:result=detail::prepareAllocatedTSIHeader(*candidate,control,error);break;
    case Kind::DMI:result=detail::prepareAllocatedDMIHeader(*candidate,control,error);break;
    case Kind::FASED:result=detail::prepareAllocatedFASEDHeader(*candidate,control,error);break;
    // GroundTestBridgeModule.genHeader intentionally emits no constructor.
    // Its complete helper, token binding and allocated control route have
    // already been validated above; never invent a runtime driver for it.
    case Kind::GroundTest:result=success();break;
    }
    if(failed(result))return failure();
  }
  auto updated=cast<DictionaryAttr>((*candidate)->getAttrOfType<ArrayAttr>("rawAnnotations")[outputIndex]);
  auto body=updated.getAs<StringAttr>("body");if(!body)return reject("FPGA widget header validation lost the output body");
  header=body.getValue().str();return success();
}
