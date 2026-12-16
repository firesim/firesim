// See LICENSE for license details.
// Native host composition shares the individually validated bridge/memory passes.
#include "goldengate/AnnotationClasses.h"
#include "goldengate/AssertionBridge.h"
#include "goldengate/AutoCounterBridge.h"
#include "goldengate/BlockDevDataQueue.h"
#include "goldengate/BlockDevMMIOBank.h"
#include "goldengate/BlockDevReadLatency.h"
#include "goldengate/BlockDevReadResponseQueue.h"
#include "goldengate/BlockDevRequestQueue.h"
#include "goldengate/BlockDevResponseScheduler.h"
#include "goldengate/BlockDevTokenEngine.h"
#include "goldengate/BlockDevWriteAckQueue.h"
#include "goldengate/BlockDevWriteLatency.h"
#include "goldengate/ClockBridgeControl.h"
#include "goldengate/GroundTestBridge.h"
#include "goldengate/ControlCatalog.h"
#include "goldengate/FASEDAddressTranslation.h"
#include "goldengate/FASEDFunctionalModelRegister.h"
#include "goldengate/FASEDHistograms.h"
#include "goldengate/FASEDHostMemory.h"
#include "goldengate/FASEDHostMemoryBuffer.h"
#include "goldengate/FASEDHostOutstanding.h"
#include "goldengate/FASEDIngressARQueue.h"
#include "goldengate/FASEDIngressAWQueue.h"
#include "goldengate/FASEDIngressCredits.h"
#include "goldengate/FASEDIngressDeadlock.h"
#include "goldengate/FASEDIngressIssue.h"
#include "goldengate/FASEDIngressOrder.h"
#include "goldengate/FASEDIngressWQueue.h"
#include "goldengate/FASEDLatencyRegisters.h"
#include "goldengate/FASEDMMIOBank.h"
#include "goldengate/FASEDModels.h"
#include "goldengate/FASEDControlBanks.h"
#include "goldengate/FASEDDRAMProfile.h"
#include "goldengate/FASEDFRFCFSBridge.h"
#include "goldengate/FASEDFRFCFSBridgeMMIO.h"
#include "goldengate/FASEDReadAdmission.h"
#include "goldengate/FASEDReadBuffer.h"
#include "goldengate/FASEDReadDeinterleaver.h"
#include "goldengate/FASEDReadLatency.h"
#include "goldengate/FASEDReadScheduler.h"
#include "goldengate/FASEDRequestLimits.h"
#include "goldengate/FASEDResponseErrors.h"
#include "goldengate/FASEDResponseReleaser.h"
#include "goldengate/FASEDStatistics.h"
#include "goldengate/FASEDTimingAWQueue.h"
#include "goldengate/FASEDTimingCycle.h"
#include "goldengate/FASEDTokenEngine.h"
#include "goldengate/FASEDWriteAdmission.h"
#include "goldengate/FASEDWriteEgress.h"
#include "goldengate/FASEDWriteLatency.h"
#include "goldengate/FASEDWritePairing.h"
#include "goldengate/FASEDWriteRetirement.h"
#include "goldengate/FPGAManagedBridgeCatalog.h"
#include "goldengate/FPGAManagedControl.h"
#include "goldengate/FPGAManagedControlRouting.h"
#include "goldengate/FPGAManagedDriverHeader.h"
#include "goldengate/FPGAManagedPrintHeader.h"
#include "goldengate/FPGAManagedTopShell.h"
#include "goldengate/FPGAManagedTracerVHeader.h"
#include "goldengate/FPGAManagedWidgetHeaders.h"
#include "goldengate/HostMemoryGeometry.h"
#include "goldengate/HostMemoryOutputBuffer.h"
#include "goldengate/HostMemoryPort.h"
#include "goldengate/HostMemoryReadArbiter.h"
#include "goldengate/HostMemoryCrossbar.h"
#include "goldengate/FASEDGeometry.h"
#include "goldengate/HostMemoryReadResponses.h"
#include "goldengate/HostMemoryWriteArbiter.h"
#include "goldengate/HostMemoryWriteResponses.h"
#include "goldengate/LoadMemWriter.h"
#include "goldengate/PeekPokeCycleEngine.h"
#include "goldengate/PrintBridgePayload.h"
#include "goldengate/ResetPulseBridge.h"
#include "goldengate/SimulationMaster.h"
#include "goldengate/SingleClockBridge.h"
#include "goldengate/TSIMMIOBank.h"
#include "goldengate/TSITokenEngine.h"
#include "goldengate/DMIBridge.h"
#include "goldengate/TSIWordQueues.h"
#include "goldengate/TracerVTokenEngine.h"
#include "goldengate/CospikeBoundary.h"
#include "goldengate/CospikeControl.h"
#include "goldengate/UARTSerialEngine.h"
#include "goldengate/VitisShim.h"
#include "goldengate/VitisSimulator.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/Verifier.h"
#include <map>
#include <set>
using namespace mlir;using namespace circt::firrtl;
namespace {
FModuleOp find(CircuitOp c,StringRef name){for(auto m:c.getOps<FModuleOp>())if(m.getName()==name)return m;return {};}
LogicalResult assemble(CircuitOp c,StringRef target,unsigned controlAddressBits,std::string &error) {
 auto reject=[&](StringRef why){error=why.str();return failure();};
 auto raw=c->getAttrOfType<ArrayAttr>("rawAnnotations");if(!raw)return reject("Vitis host assembly requires retained bridge annotations");
 std::map<std::string,unsigned> counts;
 const std::set<std::string> supported{"firechip.goldengateimplementations.GroundTestBridgeModule","midas.widgets.AssertBridgeModule","midas.widgets.AutoCounterBridgeModule","midas.widgets.ClockBridgeModule","midas.widgets.ResetPulseBridgeModule","midas.widgets.PeekPokeBridgeModule","midas.widgets.PrintBridgeModule","midas.models.FASEDMemoryTimingModel","firechip.goldengateimplementations.UARTBridgeModule","firechip.goldengateimplementations.TSIBridgeModule","firechip.goldengateimplementations.DMIBridgeModule","firechip.goldengateimplementations.BlockDevBridgeModule","firechip.goldengateimplementations.TracerVBridgeModule","firechip.goldengateimplementations.CospikeBridgeModule"};
 for(auto attr:raw) {
  auto row=dyn_cast<DictionaryAttr>(attr);auto cls=row?row.getAs<StringAttr>("class"):StringAttr{};
  if(!cls)return reject("malformed Vitis bridge annotation");
  if(cls!=goldengate::AnnotationClasses::BridgeIO)continue;
  auto widget=row.getAs<StringAttr>("widgetClass");
  // FPGATop always collects this widget's StreamFromHostCPU mixin, even
  // under LoopbackNIC. The original Vitis FPGAManagedStreamEngine requires
  // sinkParams.isEmpty, before any bridge body or stream hardware elaborates.
  if(widget&&widget=="firechip.goldengateimplementations.SimpleNICBridgeModule")
   return reject("Vitis source platform incompatibility: FPGAManagedStreamEngine does not currently support FPGA-sunk streams; SimpleNICBridgeModule declares an incoming host stream, including compile-time loopback");
  if(!widget||!supported.count(widget.getValue().str()))return reject("Vitis host assembly has an unimplemented retained bridge: "+(widget?widget.getValue().str():std::string("<missing class>")));
  ++counts[widget.getValue().rsplit('.').second.str()];
 }
 if(counts["ClockBridgeModule"]!=1||counts["ResetPulseBridgeModule"]!=1||counts["PeekPokeBridgeModule"]!=1)
  return reject("Vitis host assembly needs the actual default clock/reset/PeekPoke bridges");
 if(counts["GroundTestBridgeModule"]>1)return reject("Vitis multiple GroundTest hosts require independent native banks");
 if(counts["BlockDevBridgeModule"]>1)return reject("Vitis multiple BlockDev hosts require native indexed mapping");
 OpBuilder b(c.getContext());
 auto select=[&](StringRef prefix,unsigned count,bool publishCount=true) {
  std::string enabled="goldengate."+prefix.str()+"Enabled",number="goldengate."+prefix.str()+"Count";
  auto old=c->getAttr(enabled);auto flag=dyn_cast_or_null<BoolAttr>(old);
  if(old&&(!flag||flag.getValue()!=bool(count)))return false;
  auto oldCount=c->getAttr(number);auto integer=dyn_cast_or_null<IntegerAttr>(oldCount);
  if(oldCount&&(!integer||isa<BoolAttr>(integer)||integer.getValue().getBitWidth()>64||integer.getInt()!=count))return false;
  c->setAttr(enabled,b.getBoolAttr(count));if(count>1&&publishCount)c->setAttr(number,b.getI32IntegerAttr(count));return true;
 };
 // UARTSerialEngine publishes its count after validating all constructors;
 // an existing uartCount means those constructors were already mapped.
 if(!select("uart",counts["UARTBridgeModule"],false)||!select("tsi",counts["TSIBridgeModule"])||!select("blockDev",counts["BlockDevBridgeModule"]))
  return reject("Vitis bridge selection metadata differs from retained constructors");
 auto step=[&](StringRef phase,LogicalResult result){if(failed(result)){error=phase.str()+": "+error;return failure();}return success();};
 SmallVector<FModuleOp> payloads,stages,controls,printHosts,assertHosts,counterHosts;
 if(counts["AssertBridgeModule"]&&
    (failed(step("assertion hosts",goldengate::materializeAssertionBridgeHosts(c,controlAddressBits,1,assertHosts,error)))||
     failed(step("assertion binding",goldengate::bindAssertionBridgeHosts(c,assertHosts,error)))))return failure();
 if(counts["AutoCounterBridgeModule"]&&
    (failed(step("CSV counter hosts",goldengate::materializeAutoCounterBridgeHosts(c,controlAddressBits,1,counterHosts,error)))||
     failed(step("CSV counter binding",goldengate::bindAutoCounterBridgeHosts(c,counterHosts,error)))))return failure();
 if(counts["PrintBridgeModule"]) {
  if(failed(step("Print payloads",goldengate::materializePrintBridgePayloads(c,payloads,error)))||
     failed(step("Print token stages",goldengate::materializePrintBridgeTokenStages(c,payloads,stages,error)))||
     failed(step("Print controls",goldengate::materializePrintBridgeControls(c,payloads,stages,controls,error)))||
     failed(step("Print unbuffered hosts",goldengate::materializeUnbufferedPrintBridgeHosts(c,controls,controlAddressBits,1,printHosts,error)))||
     failed(step("Print binding",goldengate::bindUnbufferedPrintBridgeHosts(c,printHosts,error))))return failure();
 }
 if(failed(step("clock-producer",goldengate::addClockBridge(c,error))))return failure();
 if(failed(step("clock-control",goldengate::mapClockBridgeControl(c,controlAddressBits,1,error))))return failure();
 if(failed(step("reset-producer",goldengate::addResetPulseBridge(c,error))))return failure();
 if(failed(step("reset-control",goldengate::mapResetPulseBridgeControl(c,controlAddressBits,1,error))))return failure();
 if(counts["UARTBridgeModule"]) {
 if(failed(step("uart-serial",goldengate::addUARTSerialEngine(c,error))))return failure();
 if(failed(step("uart-byte-queues",goldengate::addUARTByteQueues(c,error))))return failure();
 if(failed(step("uart-mmio",goldengate::addUARTMMIOBank(c,error))))return failure();
 if(failed(step("uart-control",goldengate::mapUARTBridgeControl(c,controlAddressBits,1,error))))return failure();
 }
 if(failed(step("peek-poke-cycle",goldengate::addPeekPokeCycleEngine(c,error))))return failure();
 if(failed(step("peek-poke-mmio",goldengate::addPeekPokeMMIOBank(c,error))))return failure();
 if(failed(step("peek-poke-control",goldengate::mapPeekPokeBridgeControl(c,controlAddressBits,1,error))))return failure();

 if(counts["TracerVBridgeModule"]) {
  if(failed(step("TracerV token engine",goldengate::attachTracerVTokenEngine(c,c.getName(),error)))||
     failed(step("TracerV trigger",goldengate::addTracerVTriggerConfig(c,error)))||
     failed(step("TracerV control",goldengate::mapTracerVBridgeControl(c,controlAddressBits,1,error))))return failure();
 }
 if(counts["CospikeBridgeModule"] && failed(step("Cospike token engines",
     goldengate::attachCospikeTokenEngines(c,c.getName(),"GGCospikeTokenWrapper",error))))return failure();
 if(counts["CospikeBridgeModule"]&&failed(step("cospike-control",goldengate::attachCospikeControls(c,controlAddressBits,1,error))))return failure();
 if(counts["GroundTestBridgeModule"]) {
  if(failed(step("GroundTest bank/binding",goldengate::addGroundTestBridge(c,c.getName(),error)))||
     failed(step("GroundTest control",goldengate::mapGroundTestBridgeControl(c,controlAddressBits,1,error))))return failure();
 }
 FModuleOp engine;goldengate::FPGAManagedBridgeOptions streamOptions;
 streamOptions.controlAddressBits=controlAddressBits;
 if(failed(step("ordinary FPGA streams",goldengate::mapFPGAManagedBridgeSources(c,streamOptions,engine,error))))return failure();
 bool hasMemory;if(failed(goldengate::getHostMemoryEnabled(c,hasMemory,error)))return failure();
 if(hasMemory) {
 if(failed(step("loadmem-writer",goldengate::attachLoadMemWriter(c,c.getName(),error))))return failure();
 if(failed(step("addLoadMemRequests",goldengate::addLoadMemRequests(c,error))))return failure();
 if(failed(step("addLoadMemWriteMMIO",goldengate::addLoadMemWriteMMIO(c,error))))return failure();
 if(failed(step("addLoadMemWriteData",goldengate::addLoadMemWriteData(c,error))))return failure();
 if(failed(step("addLoadMemReadRequests",goldengate::addLoadMemReadRequests(c,error))))return failure();
 if(failed(step("addLoadMemReadData",goldengate::addLoadMemReadData(c,error))))return failure();
 if(failed(step("loadmem-control",goldengate::mapLoadMemControl(c,controlAddressBits,1,error))))return failure();
 }
 FModuleOp simBank;
 if(failed(step("simulation-master-bank",goldengate::materializeSimulationMasterBank(c,simBank,error))))return failure();
 if(failed(step("simulation-master-attach",goldengate::attachSimulationMasterBank(c,simBank,c.getName(),error))))return failure();
 if(failed(step("simulation-master-control",goldengate::mapSimulationMasterControl(c,controlAddressBits,1,error))))return failure();
 if(counts["TSIBridgeModule"]) {
 if(failed(step("tsi-token",goldengate::attachTSITokenEngine(c,c.getName(),error))))return failure();
 if(failed(step("tsi-word-queues",goldengate::addTSIWordQueues(c,error))))return failure();
 if(failed(step("tsi-mmio",goldengate::addTSIMMIOBank(c,error))))return failure();
 if(failed(step("tsi-control",goldengate::mapTSIBridgeControl(c,controlAddressBits,1,error))))return failure();
 }
 if(counts["DMIBridgeModule"]) {
 SmallVector<FModuleOp> dmiHosts;
 if(failed(step("dmi-hosts",goldengate::materializeDMIBridgeHosts(c,controlAddressBits,1,dmiHosts,error)))||
    failed(step("dmi-binding",goldengate::attachDMIBridgeHosts(c,dmiHosts,error))))return failure();
 }
 if(counts["BlockDevBridgeModule"]) {
 if(failed(step("blockdev-token",goldengate::attachBlockDevTokenEngine(c,c.getName(),error))))return failure();
 if(failed(step("addBlockDevRequestQueue",goldengate::addBlockDevRequestQueue(c,error))))return failure();
 if(failed(step("addBlockDevDataQueue",goldengate::addBlockDevDataQueue(c,error))))return failure();
 if(failed(step("addBlockDevReadResponseQueue",goldengate::addBlockDevReadResponseQueue(c,error))))return failure();
 if(failed(step("addBlockDevWriteAckQueue",goldengate::addBlockDevWriteAckQueue(c,error))))return failure();
 if(failed(step("addBlockDevMMIOBank",goldengate::addBlockDevMMIOBank(c,error))))return failure();
 if(failed(step("blockdev-control",goldengate::mapBlockDevBridgeControl(c,controlAddressBits,1,error))))return failure();
 if(failed(step("blockdev-write-latency",goldengate::attachBlockDevWriteLatency(c,c.getName(),error))))return failure();
 if(failed(step("blockdev-read-latency",goldengate::addBlockDevReadLatency(c,error))))return failure();
 if(failed(step("blockdev-response-scheduler",goldengate::addBlockDevResponseScheduler(c,error))))return failure();
 }
 if(counts["FASEDMemoryTimingModel"]) {
 if(failed(step("fased-token",goldengate::attachFASEDTokenEngine(c,c.getName(),error))))return failure();
 if(failed(step("addFASEDHostOutstanding",goldengate::addFASEDHostOutstanding(c,error))))return failure();
 if(failed(step("addFASEDIngressAWQueue",goldengate::addFASEDIngressAWQueue(c,error))))return failure();
 if(failed(step("addFASEDIngressWQueue",goldengate::addFASEDIngressWQueue(c,error))))return failure();
 if(failed(step("addFASEDIngressARQueue",goldengate::addFASEDIngressARQueue(c,error))))return failure();
 if(failed(step("addFASEDIngressCredits",goldengate::addFASEDIngressCredits(c,error))))return failure();
 if(failed(step("addFASEDIngressOrder",goldengate::addFASEDIngressOrder(c,error))))return failure();
 if(failed(step("addFASEDIngressIssue",goldengate::addFASEDIngressIssue(c,error))))return failure();
 if(failed(step("addFASEDIngressDeadlock",goldengate::addFASEDIngressDeadlock(c,error))))return failure();
 if(failed(step("addFASEDReadBuffer",goldengate::addFASEDReadBuffer(c,error))))return failure();
 if(failed(step("addFASEDReadScheduler",goldengate::addFASEDReadScheduler(c,error))))return failure();
 if(failed(step("addFASEDWriteEgress",goldengate::addFASEDWriteEgress(c,error))))return failure();
 // DDR profiles own their timing model, programming/status bank and
 // functional selection; LatencyPipe's limit/latency fragments do not exist.
 bool explicitLatencyPipe;if(failed(goldengate::getExplicitFASEDLatencyPipe(c,explicitLatencyPipe,error)))return failure();
 auto capacity=c->getAttrOfType<IntegerAttr>("goldengate.fasedBaseCapacity");
 bool dram=goldengate::isFASEDLatencyPipeLLC(c)||c->hasAttr("goldengate.fasedDRAMProfile")||(!explicitLatencyPipe&&capacity&&capacity.getInt()==32);
 if(dram) {
  SmallVector<goldengate::FASEDControlBanks> banks;
  if(failed(step("DDR control banks",goldengate::materializeFASEDControlBanks(c,banks,error))))return failure();
  if(banks.empty()||!banks.front().dram)return reject("Vitis DDR profile has no native programming bank");
  if(failed(step("DDR timing/functional model",goldengate::addFASEDFRFCFSBridge(c,error)))||
     failed(step("DDR programming/status attachment",goldengate::attachFASEDFRFCFSMMIO(c,banks.front().dram,error))))return failure();
 } else {
 if(failed(step("addFASEDResponseReleaser",goldengate::addFASEDResponseReleaser(c,error))))return failure();
 if(failed(step("addFASEDTimingCycle",goldengate::addFASEDTimingCycle(c,error))))return failure();
 if(failed(step("addFASEDReadLatency",goldengate::addFASEDReadLatency(c,error))))return failure();
 if(failed(step("addFASEDWriteLatency",goldengate::addFASEDWriteLatency(c,error))))return failure();
 if(failed(step("addFASEDTimingAWQueue",goldengate::addFASEDTimingAWQueue(c,error))))return failure();
 if(failed(step("addFASEDWritePairing",goldengate::addFASEDWritePairing(c,error))))return failure();
 if(failed(step("bindFASEDWriteRetirement",goldengate::bindFASEDWriteRetirement(c,error))))return failure();
 if(failed(step("bindFASEDWriteAdmission",goldengate::bindFASEDWriteAdmission(c,error))))return failure();
 if(failed(step("bindFASEDReadAdmission",goldengate::bindFASEDReadAdmission(c,error))))return failure();
 if(failed(step("addFASEDRequestLimits",goldengate::addFASEDRequestLimits(c,error))))return failure();
 if(failed(step("addFASEDLatencyRegisters",goldengate::addFASEDLatencyRegisters(c,error))))return failure();
 if(failed(step("addFASEDFunctionalModelRegister",goldengate::addFASEDFunctionalModelRegister(c,error))))return failure();
 if(failed(step("addFASEDResponseErrors",goldengate::addFASEDResponseErrors(c,error))))return failure();
 if(failed(step("addFASEDStatistics",goldengate::addFASEDStatistics(c,error))))return failure();
 if(failed(step("addFASEDHistograms",goldengate::addFASEDHistograms(c,error))))return failure();
 if(failed(step("addFASEDMMIOBank",goldengate::addFASEDMMIOBank(c,error))))return failure();
 }
 if(failed(step("fased-control",goldengate::mapFASEDBridgeControl(c,controlAddressBits,1,error))))return failure();
 }

 SmallVector<goldengate::ControlMMIOWidget> widgets;SmallVector<goldengate::ControlMMIORegion> regions;
 if(failed(step("control allocation",goldengate::allocateFPGAManagedControlMMIORegions(c,engine,controlAddressBits,widgets,regions,error))))return failure();
 FModuleOp router,control;
 goldengate::FPGAManagedControlRouterOptions routerOptions;
 routerOptions.addressBits=controlAddressBits;
 if(failed(step("control router",goldengate::materializeFPGAManagedControlRouter(c,routerOptions,regions,router,error))))return failure();
 const std::map<std::string,std::string> roots{{"GroundTestBridgeModule","groundTestBridge_ctrl"},{"FPGAManagedStreamEngine","fpga_stream_ctrl"},{"SimulationMaster","simulationMaster_ctrl"},{"ClockBridgeModule","clockBridge_ctrl"},{"ResetPulseBridgeModule","resetBridge_ctrl"},{"PeekPokeBridgeModule","peekPokeBridge_ctrl"},{"UARTBridgeModule","uartBridge_ctrl"},{"TSIBridgeModule","tsiBridge_ctrl"},{"DMIBridgeModule","dmiBridge_ctrl"},{"BlockDevBridgeModule","blockdevBridge_ctrl"},{"FASEDMemoryTimingModel","fasedBridge_ctrl"},{"LoadMemWidget","loadmem_ctrl"},{"TracerVBridgeModule","tracerv_ctrl"},{"CospikeBridgeModule","cospike_ctrl"}};
 std::map<std::string,std::string> printPorts;
 for(StringRef registry:{"goldengate.assertionHostBindings","goldengate.autocounterHostBindings"}) {
  for(auto owner:c.getOps<FModuleOp>())if(auto bindings=owner->getAttrOfType<ArrayAttr>(registry))
   for(auto attr:bindings){auto row=dyn_cast<DictionaryAttr>(attr);auto name=row?row.getAs<StringAttr>("widgetName"):StringAttr{},port=row?row.getAs<StringAttr>("controlPort"):StringAttr{};if(!name||!port||!printPorts.emplace(name.getValue().str(),port.getValue().str()).second)return reject("Vitis instrumentation control registry is ambiguous");}
 }
 if(!printHosts.empty()) {
  auto owner=find(c,"GGPrintBridgeHostWrapper");auto bindings=owner?owner->getAttrOfType<ArrayAttr>("goldengate.printHostBindings"):ArrayAttr{};
  if(!bindings)return reject("Vitis Print control registry is missing");
  for(auto attr:bindings){auto row=dyn_cast<DictionaryAttr>(attr);auto name=row?row.getAs<StringAttr>("widgetName"):StringAttr{},port=row?row.getAs<StringAttr>("controlPort"):StringAttr{};if(!name||!port||!printPorts.emplace(name.getValue().str(),port.getValue().str()).second)return reject("Vitis Print control registry is ambiguous");}
 }
 SmallVector<goldengate::ControlWidgetPort> selected;
 for(auto widget:widgets) {
  auto [cls,index]=widget.name.rsplit('_');unsigned ordinal;if(index.getAsInteger(10,ordinal))return reject("Vitis control widget has no source ordinal");
  if(cls=="PrintBridgeModule"||cls=="AssertBridgeModule"||cls=="AutoCounterBridgeModule"){auto it=printPorts.find(widget.name.str());if(it==printPorts.end())return reject("Vitis instrumented widget has no control port");selected.push_back({widget.name.str(),it->second});}
  else {auto it=roots.find(cls.str());if(it==roots.end())return reject("Vitis widget has no native control route: "+widget.name.str());selected.push_back({widget.name.str(),it->second+(ordinal?"_"+std::to_string(ordinal):"")});}
 }
 if(failed(step("complete control binding",goldengate::attachFPGAManagedControlRouter(c,router,selected,{},control,error))))return failure();
 if(hasMemory) {
 if(failed(step("attachFASEDHostMemory",goldengate::attachFASEDHostMemory(c,c.getName(),error))))return failure();
 if(failed(step("addFASEDAddressTranslation",goldengate::addFASEDAddressTranslation(c,error))))return failure();
 if(failed(step("addFASEDReadDeinterleaver",goldengate::addFASEDReadDeinterleaver(c,error))))return failure();
 if(failed(step("addFASEDHostMemoryBuffer",goldengate::addFASEDHostMemoryBuffer(c,error))))return failure();
 unsigned modelCount;
 if(failed(step("host memory source selection",goldengate::getFASEDModelCount(c,modelCount,error))))return failure();
 if(modelCount>1||goldengate::getFASEDGeometry(c).idBits!=4||c->hasAttr("goldengate.hostMemoryIDReuse")) {
  if(failed(step("multi-source host memory crossbar",goldengate::attachFASEDHostMemoryCrossbar(c,error))))return failure();
 } else {
 if(failed(step("addHostMemoryWriteArbiter",goldengate::addHostMemoryWriteArbiter(c,error))))return failure();
 if(failed(step("routeHostMemoryWriteResponses",goldengate::routeHostMemoryWriteResponses(c,error))))return failure();
 if(failed(step("addHostMemoryReadArbiter",goldengate::addHostMemoryReadArbiter(c,error))))return failure();
 if(failed(step("routeHostMemoryReadResponses",goldengate::routeHostMemoryReadResponses(c,error))))return failure();
 if(failed(step("addHostMemoryOutputBuffer",goldengate::addHostMemoryOutputBuffer(c,error))))return failure();
 if(failed(step("specializeHostMemoryPort",goldengate::specializeHostMemoryPort(c,error))))return failure();
 }
 }

 if(failed(step("complete driver publication",goldengate::prepareFPGAManagedDriverHeaders(c,c.getName(),control,engine,target,error)))||
    failed(step("ordinary FPGA top shell",goldengate::attachFPGAManagedTopShell(c,c.getName(),control,engine,error)))||
    failed(step("physical Vitis shim",goldengate::assembleVitisShim(c,error))))return failure();
 return success();
}
} // namespace
LogicalResult goldengate::assembleVitisSimulator(CircuitOp c,StringRef target,std::string &error,unsigned controlAddressBits) {
 if(controlAddressBits<3||controlAddressBits>63){error="Vitis control address width must be from3 through63";return failure();}
 if(!c||target.empty()||target.contains('\0')){error="Vitis simulator needs an active circuit and original target name";return failure();}
 OwningOpRef<CircuitOp> staged(cast<CircuitOp>(c->clone()));
 if(failed(assemble(*staged,target,controlAddressBits,error)))return failure();
 if(failed(verify(*staged))){error="complete Vitis simulator failed FIRRTL verification";return failure();}
 c->setAttrs(staged->getOperation()->getAttrDictionary());c->getRegion(0).takeBody(staged->getOperation()->getRegion(0));return success();
}
