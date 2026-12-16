// See LICENSE for license details.
// Import native Chisel CHIRRTL or legacy reference FIRRTL while retaining
// FireSim annotations, then compile or inventory the CIRCT operations.
#include "circt/Dialect/FIRRTL/CHIRRTLDialect.h"
#include "circt/Dialect/FIRRTL/FIRParser.h"
#include "circt/Dialect/FIRRTL/FIREmitter.h"
#include "circt/Dialect/FIRRTL/FIRRTLAnnotations.h"
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include "circt/Dialect/FIRRTL/Passes.h"
#include "mlir/Pass/PassManager.h"
#include "circt/Dialect/HW/HWDialect.h"
#include "goldengate/CPUStreamWrite.h"
#include "goldengate/CPUStreamRead.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/AnnotationTargetIndex.h"
#include "goldengate/LabelSRAMModels.h"
#include "goldengate/SRAMModelChannels.h"
#include "goldengate/RAMModelAdapter.h"
#include "goldengate/AsyncRAMModel.h"
#include "goldengate/AnnotationEmission.h"
#include "goldengate/MetasimInterfaceHeader.h"
#include "goldengate/SimulationMasterHeader.h"
#include "goldengate/ClockBridgeHeader.h"
#include "goldengate/ResetPulseHeader.h"
#include "goldengate/LoadMemHeader.h"
#include "goldengate/PeekPokeHeader.h"
#include "goldengate/UARTHeader.h"
#include "goldengate/TSIHeader.h"
#include "goldengate/BlockDevHeader.h"
#include "goldengate/BlockDevInstances.h"
#include "goldengate/TracerVHeader.h"
#include "goldengate/CospikeBoundary.h"
#include "goldengate/CospikeControl.h"
#include "goldengate/CospikeStreams.h"
#include "goldengate/CTCBridge.h"
#include "goldengate/PrintBridgeHeader.h"
#include "goldengate/RocketDriverHeader.h"
#include "goldengate/CPUManagedStreamHeader.h"
#include "goldengate/NICHeader.h"
#include "goldengate/NICLoopbackControl.h"
#include "goldengate/DeduplicateModels.h"
#include "goldengate/FASEDHeader.h"
#include "goldengate/FASEDFRFCFSBridge.h"
#include "goldengate/FASEDFRFCFSBridgeMMIO.h"
#include "goldengate/FASEDFRFCFSMMIO.h"
#include "goldengate/XDCEmission.h"
#include "goldengate/XilinxHostSpecialization.h"
#include "goldengate/SimulatorRTL.h"
#include "goldengate/AutoCounterAnalysis.h"
#include "goldengate/AutoILAAnalysis.h"
#include "goldengate/AutoILAWiring.h"
#include "goldengate/AutoCounterResetGate.h"
#include "goldengate/AutoCounterPrintfValues.h"
#include "goldengate/AutoCounterSynthesis.h"
#include "goldengate/AssertionSynthesis.h"
#include "goldengate/AssertionBridge.h"
#include "goldengate/AutoCounterPipeline.h"
#include "goldengate/AutoCounterControl.h"
#include "goldengate/InstrumentationControl.h"
#include "goldengate/PrintStubs.h"
#include "llvm/ADT/StringSet.h"
#include <functional>
#include "goldengate/PrintWiring.h"
#include "goldengate/PrintBridgePayload.h"
#include "goldengate/GlobalResetWiring.h"
#include "goldengate/HostClockWiring.h"
#include "goldengate/BridgeAnalysis.h"
#include "goldengate/ControlCatalog.h"
#include "mlir/Parser/Parser.h"
#include "goldengate/ChannelAnalysis.h"
#include "goldengate/ChannelClockInfo.h"
#include "goldengate/CombDependencyAnalysis.h"
#include "goldengate/ExternalModuleDependencies.h"
#include "goldengate/FAMEFiredState.h"
#include "goldengate/FAMEDefaults.h"
#include "goldengate/FindDefaultClocks.h"
#include "goldengate/PromotePassthroughConnections.h"
#include "goldengate/ExtractModel.h"
#include "goldengate/WrapTop.h"
#include "goldengate/LabelMultiThreadedInstances.h"
#include "goldengate/FAME5ThreadedState.h"
#include "goldengate/FAME5Models.h"
#include "goldengate/FAMEModelControls.h"
#include "goldengate/FAMEModelGraph.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "goldengate/AutoCounterBridge.h"
#include "goldengate/LowerTypes.h"
#include "goldengate/CoerceAsyncToSyncReset.h"
#include "goldengate/ChannelExcision.h"
#include "goldengate/InferModelPorts.h"
#include "goldengate/FAMEFinishing.h"
#include "goldengate/FAMEHostControl.h"
#include "goldengate/FAMEInputChannel.h"
#include "goldengate/FAMEClockEnable.h"
#include "goldengate/FAMEAnnotations.h"
#include "goldengate/RemainingFanout.h"
#include "goldengate/FAMEInputReady.h"
#include "goldengate/FAMEPortAnalysis.h"
#include "goldengate/FAMEOutputValid.h"
#include "goldengate/FAMEOutputChannel.h"
#include "goldengate/FAMEPipeChannel.h"
#include "goldengate/FAMEReadyValidChannel.h"
#include "goldengate/FAMEClockChannel.h"
#include "goldengate/SingleClockBridge.h"
#include "goldengate/ClockBridgeControl.h"
#include "goldengate/ControlErrorSlave.h"
#include "goldengate/ControlAddressDecode.h"
#include "goldengate/ControlWriteRoute.h"
#include "goldengate/ControlWriteDispatch.h"
#include "goldengate/ControlWidgetWrites.h"
#include "goldengate/ControlReadDispatch.h"
#include "goldengate/ControlReadTracker.h"
#include "goldengate/ControlReadArbiter.h"
#include "goldengate/ControlWriteArbiter.h"
#include "goldengate/ControlWriteTracker.h"
#include "goldengate/SimulationMaster.h"
#include "goldengate/SimulationMasterControl.h"
#include "goldengate/FASEDHostMemory.h"
#include "goldengate/FASEDAddressTranslation.h"
#include "goldengate/FASEDReadDeinterleaver.h"
#include "goldengate/FASEDHostMemoryBuffer.h"
#include "goldengate/HostMemoryWriteArbiter.h"
#include "goldengate/HostMemoryWriteResponses.h"
#include "goldengate/HostMemoryReadArbiter.h"
#include "goldengate/HostMemoryReadResponses.h"
#include "goldengate/HostMemoryOutputBuffer.h"
#include "goldengate/HostMemoryPort.h"
#include "goldengate/HostMemoryCrossbar.h"
#include "goldengate/HostMemoryGeometry.h"
#include "goldengate/FASEDGeometry.h"
#include "goldengate/CPUStreamPort.h"
#include "goldengate/FPGATopShell.h"
#include "goldengate/F1Shim.h"
#include "goldengate/VitisSimulator.h"
#include "goldengate/TSITokenEngine.h"
#include "goldengate/DMIBridge.h"
#include "goldengate/BlockDevTokenEngine.h"
#include "goldengate/BlockDevWriteLatency.h"
#include "goldengate/BlockDevReadLatency.h"
#include "goldengate/BlockDevResponseScheduler.h"
#include "goldengate/FASEDTokenEngine.h"
#include "goldengate/FASEDHostOutstanding.h"
#include "goldengate/FASEDIngressAWQueue.h"
#include "goldengate/FASEDIngressWQueue.h"
#include "goldengate/FASEDIngressARQueue.h"
#include "goldengate/FASEDIngressCredits.h"
#include "goldengate/FASEDIngressIssue.h"
#include "goldengate/FASEDIngressDeadlock.h"
#include "goldengate/FASEDReadBuffer.h"
#include "goldengate/FASEDReadScheduler.h"
#include "goldengate/FASEDWriteEgress.h"
#include "goldengate/FASEDResponseReleaser.h"
#include "goldengate/FASEDTimingCycle.h"
#include "goldengate/FASEDReadLatency.h"
#include "goldengate/FASEDWriteLatency.h"
#include "goldengate/FASEDTimingAWQueue.h"
#include "goldengate/FASEDWritePairing.h"
#include "goldengate/FASEDWriteRetirement.h"
#include "goldengate/FASEDWriteAdmission.h"
#include "goldengate/FASEDReadAdmission.h"
#include "goldengate/FASEDRequestLimits.h"
#include "goldengate/FASEDControlBanks.h"
#include "goldengate/FASEDLatencyRegisters.h"
#include "goldengate/FASEDFunctionalModelRegister.h"
#include "goldengate/FASEDResponseErrors.h"
#include "goldengate/FASEDStatistics.h"
#include "goldengate/FASEDHistograms.h"
#include "goldengate/FASEDMMIOBank.h"
#include "goldengate/FASEDIngressOrder.h"
#include "goldengate/BlockDevRequestQueue.h"
#include "goldengate/BlockDevDataQueue.h"
#include "goldengate/BlockDevReadResponseQueue.h"
#include "goldengate/BlockDevWriteAckQueue.h"
#include "goldengate/BlockDevMMIOBank.h"
#include "goldengate/TSIWordQueues.h"
#include "goldengate/NICTokenQueues.h"
#include "goldengate/NICPacketAdapters.h"
#include "goldengate/NICCPUStreamQueues.h"
#include "goldengate/NICMMIOBank.h"
#include "goldengate/TSIMMIOBank.h"
#include "goldengate/ResetPulseBridge.h"
#include "goldengate/PeekPokeCycleEngine.h"
#include "goldengate/TracerVTokenEngine.h"
#include "goldengate/LoadMemWriter.h"
#include "goldengate/UARTSerialEngine.h"
#include "goldengate/GroundTestBridge.h"
#include "goldengate/HierarchyAnalysis.h"
#include "goldengate/ModelAnalysis.h"
#include "goldengate/TargetUtils.h"
#include "goldengate/TriggerWiring.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/MLIRContext.h"
#include "mlir/IR/Verifier.h"
#include "mlir/Support/Timing.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/JSON.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/SourceMgr.h"
#include "llvm/Support/raw_ostream.h"
#include <map>
#include <set>
#include <string>
#include <tuple>
#include "goldengate/FASEDDRAMProfile.h"

using namespace circt;
using namespace circt::firrtl;

static int fail(llvm::StringRef message) {
  llvm::errs() << "goldengate-circt: " << message << '\n';
  return 1;
}

// Intermediate MLIR is diagnostic output, never an input to a later pass.
// Avoid both serialization and empty placeholder files in normal compilation.
static std::vector<std::string> debugSnapshotFilters;
static std::error_code emitDebugSnapshot(mlir::Operation *module,
                                        llvm::StringRef path, bool enabled,
                                        bool appendNewline = true) {
  if (!enabled)
    return {};
  if (!debugSnapshotFilters.empty() && llvm::none_of(debugSnapshotFilters, [&](const auto &filter) {
        return llvm::sys::path::filename(path).contains(filter);
      })) return {};
  std::error_code ec;
  llvm::raw_fd_ostream out(path, ec);
  if (ec)
    return ec;
  module->print(out);
  if (appendNewline)
    out << '\n';
  out.close();
  return {};
}

static mlir::LogicalResult emitAutoILAAnalysis(CircuitOp circuit,
    llvm::StringRef outputDir, std::string &error) {
  llvm::SmallVector<goldengate::AutoILAProbe> probes;
  if (failed(goldengate::analyzeAutoILAProbes(circuit, probes, error)))
    return mlir::failure();
  llvm::json::Array summary;
  for (auto &probe : probes) {
    llvm::json::Array path;
    for (auto instance : probe.path) path.push_back(instance.getName().str());
    path.push_back(probe.leafName);
    summary.push_back(llvm::json::Object{
        {"index", probe.index}, {"target", probe.target},
        {"width", probe.width}, {"is_port", probe.isPort},
        {"path", std::move(path)}, {"suggested_name", probe.suggestedName}});
  }
  llvm::SmallString<256> path(outputDir);
  llvm::sys::path::append(path, "autoila-probes.json");
  std::error_code ec;
  llvm::raw_fd_ostream out(path, ec);
  if (ec) {
    error = "cannot write AutoILA analysis: " + ec.message();
    return mlir::failure();
  }
  out << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(summary)));
  llvm::outs() << "Resolved " << probes.size() << " CIRCT AutoILA probes in " << path << '\n';
  return mlir::success();
}

int main(int argc, char **argv) {
  llvm::errs() << "\033[1;31mThis is the experimental CIRCT compiler. "
                  "Use cy --flags to set FIRESIM_USE_CIRCT to 0, or unset it, "
                  "to use the old Scala Firrtl Compiler.\033[0m\n";

  bool materializeRAM = argc == 8 && llvm::StringRef(argv[6]) == "--materialize-ram-model";
  bool emitAsyncRAM = argc == 8 && llvm::StringRef(argv[6]) == "--emit-async-ram";
  bool wrapRAMModel = argc == 9 && llvm::StringRef(argv[6]) == "--wrap-ram-model";
  bool rewriteOutputValids =
      argc == 8 &&
      llvm::StringRef(argv[6]) == "--rewrite-fame-output-valid-from";
  bool addHostControl = argc == 8 &&
                        llvm::StringRef(argv[6]) == "--add-fame-host-control-to";
  bool rewriteInputChannel =
      argc == 8 && llvm::StringRef(argv[6]) == "--rewrite-fame-input-channel";
  bool rewriteOutputChannel =
      argc == 8 && llvm::StringRef(argv[6]) == "--rewrite-fame-output-channel";
  bool rewriteInputsWithOutput =
      argc == 8 && llvm::StringRef(argv[6]) == "--rewrite-fame-inputs-with-output";
  bool applyFAMEDefaults =
      argc == 7 && llvm::StringRef(argv[6]) == "--apply-fame-defaults";
  bool promotePassthrough =
      argc == 7 && llvm::StringRef(argv[6]) == "--promote-passthrough";
  bool extractSRAMs =
      argc == 7 && llvm::StringRef(argv[6]) == "--extract-sram-models";
  bool analyzeSRAMChannels =
      argc == 7 && llvm::StringRef(argv[6]) == "--analyze-sram-channels";
  bool rewriteSRAMHardware =
      argc == 7 && llvm::StringRef(argv[6]) == "--rewrite-sram-hardware";
  bool rewriteSRAMModels =
      argc == 7 && llvm::StringRef(argv[6]) == "--rewrite-sram-models";
  bool rewriteSRAMTransport =
      argc == 7 && llvm::StringRef(argv[6]) == "--rewrite-sram-transport";
  bool rewriteSRAMParentFAME =
      argc == 7 && llvm::StringRef(argv[6]) == "--rewrite-sram-parent-fame";
  bool rewriteSRAMFAME =
      argc == 7 && llvm::StringRef(argv[6]) == "--rewrite-sram-fame";
  bool rewriteSRAMClocks =
      argc == 7 && llvm::StringRef(argv[6]) == "--rewrite-sram-clocks";
  bool extractModels = extractSRAMs ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--extract-models");
  bool wrapTop = argc == 7 && llvm::StringRef(argv[6]) == "--wrap-top";
  bool updateBridgeClocks =
      argc == 7 && llvm::StringRef(argv[6]) == "--update-bridge-clocks";
  bool xilinxFAME5Models = argc == 7 &&
      llvm::StringRef(argv[6]) == "--multi-thread-fame5-models-xilinx";
  bool multiThreadFAME5Models = xilinxFAME5Models || (argc == 7 &&
      llvm::StringRef(argv[6]) == "--multi-thread-fame5-models");
  bool graphBoundary = argc == 7 &&
      llvm::StringRef(argv[6]) == "--rewrite-fame-model-graph-boundary";
  bool rewriteModelGraph = graphBoundary || (argc == 7 &&
      llvm::StringRef(argv[6]) == "--rewrite-fame-model-graph");
  bool bindAutoCounterControl = argc == 7 &&
      llvm::StringRef(argv[6]) == "--bind-autocounter-control";
  bool bindAutoCounterHosts = bindAutoCounterControl || (argc == 7 &&
      llvm::StringRef(argv[6]) == "--bind-autocounter-hosts");
  bool materializeAutoCounterHosts = bindAutoCounterHosts || (argc == 7 &&
      llvm::StringRef(argv[6]) == "--materialize-autocounter-hosts");
  bool threadFAME5Registers = argc == 10 &&
      llvm::StringRef(argv[6]) == "--thread-fame5-registers";
  bool threadFAME5Memories = argc == 10 &&
      llvm::StringRef(argv[6]) == "--thread-fame5-memories";
  bool labelMultiThreaded =
      argc == 7 &&
      (llvm::StringRef(argv[6]) == "--label-multithreaded-models=on" ||
       llvm::StringRef(argv[6]) == "--label-multithreaded-models=off");
  bool inferDefaultClocks =
      argc == 7 && llvm::StringRef(argv[6]) == "--infer-default-clocks";
  bool exciseChannels =
      argc == 7 && llvm::StringRef(argv[6]) == "--excise-channels";
  bool inferModelPorts =
      argc == 7 && llvm::StringRef(argv[6]) == "--infer-model-ports";
  bool promoteGroundBridges =
      argc == 7 && llvm::StringRef(argv[6]) == "--promote-ground-bridges";
  bool promoteAggregateBridges =
      argc == 7 && llvm::StringRef(argv[6]) == "--promote-aggregate-bridges";
  bool resolveDontTouch =
      argc == 7 && llvm::StringRef(argv[6]) == "--resolve-dont-touch";
  bool labelSRAMs = extractSRAMs ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--label-sram-models");
  bool lowerTypes =
      argc == 7 && llvm::StringRef(argv[6]) == "--lower-types";
  bool analyzeAutoCounter =
      argc == 7 && llvm::StringRef(argv[6]) == "--analyze-autocounter";
  bool synthesizeInstrumentationSourceControl =
      argc == 7 && llvm::StringRef(argv[6]) == "--synthesize-instrumentation-source-control";
  bool synthesizeInstrumentationControl = synthesizeInstrumentationSourceControl ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--synthesize-instrumentation-control");
  bool synthesizeAutoCounterCSVControl =
      argc == 7 && llvm::StringRef(argv[6]) == "--synthesize-autocounter-csv-control";
  bool synthesizeAutoCounterCSVBindings = synthesizeAutoCounterCSVControl ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--synthesize-autocounter-csv-bindings");
  bool synthesizeAutoCounterCSVHosts =
      argc == 7 && llvm::StringRef(argv[6]) == "--synthesize-autocounter-csv-hosts";
  bool synthesizeAutoCounterCSV = synthesizeAutoCounterCSVBindings || synthesizeAutoCounterCSVHosts ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--synthesize-autocounter-csv");
  bool addNICLoopbackStreams =
      argc == 7 && llvm::StringRef(argv[6]) == "--add-nic-loopback-streams";
  bool addNICLoopbackControl = addNICLoopbackStreams ||
      argc == 7 && llvm::StringRef(argv[6]) == "--add-nic-loopback-control";
  bool addNICLoopbackTokens = addNICLoopbackControl ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--add-nic-loopback-tokens");
  bool synthesizeNICLoopbackControl =
      argc == 7 && llvm::StringRef(argv[6]) == "--synthesize-nic-loopback-control";
  bool analyzeAutoILA =
      argc == 7 && llvm::StringRef(argv[6]) == "--analyze-ila";
  bool wireILAWrapper =
      argc == 7 && llvm::StringRef(argv[6]) == "--wire-ila-wrapper";
  bool wireILAProbes =
      argc == 7 && llvm::StringRef(argv[6]) == "--wire-ila-probes";
  bool gateAutoCounter =
      argc == 7 && llvm::StringRef(argv[6]) == "--gate-autocounter-events";
  bool gateSelectedAutoCounter =
      argc == 7 && llvm::StringRef(argv[6]) == "--gate-selected-autocounter-events";
  bool synthesizeAutoCounterValues =
      argc == 7 && llvm::StringRef(argv[6]) == "--synthesize-autocounter-printf-values";
  bool wireAutoCounterPrintReset =
      argc == 7 && llvm::StringRef(argv[6]) == "--wire-autocounter-print-reset";
  bool completeAutoCounterPrintSynthesis = wireAutoCounterPrintReset ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--complete-autocounter-print-synthesis");
  bool synthesizeAutoCounterPrintChannels = completeAutoCounterPrintSynthesis ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--synthesize-autocounter-print-channels");
  bool completeAutoCounterPrintWiring = synthesizeAutoCounterPrintChannels ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--complete-autocounter-print-wiring");
  bool analyzeAutoCounterPrintClocks = completeAutoCounterPrintWiring ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--analyze-autocounter-print-clocks");
  bool wireAutoCounterStubs = analyzeAutoCounterPrintClocks ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--wire-autocounter-print-stubs");
  // Standalone debug boundaries can also consume recorded post-FAME inputs.
  // The baseline pipeline can now carry enabled prints through FAME and stop
  // after binding their local hosts, before global platform allocation.
  bool bindPrintHostConstructors =
      argc == 7 && llvm::StringRef(argv[6]) == "--bind-print-host-constructors";
  bool materializePrintHostConstructors = bindPrintHostConstructors ||
      argc == 7 && llvm::StringRef(argv[6]) == "--materialize-print-host-constructors";
  bool materializePrintHosts = materializePrintHostConstructors ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--materialize-print-hosts");
  bool materializePrintStreamConstructors =
      argc == 7 && llvm::StringRef(argv[6]) == "--materialize-print-stream-constructors";
  bool materializePrintStreams = materializePrintStreamConstructors ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--materialize-print-streams");
  bool materializePrintAXIConstructors =
      argc == 7 && llvm::StringRef(argv[6]) == "--materialize-print-axi-constructors";
  bool materializePrintAXI = materializePrintAXIConstructors ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--materialize-print-axi");
  bool materializePrintConfigConstructors = materializePrintAXIConstructors ||
      argc == 7 && llvm::StringRef(argv[6]) == "--materialize-print-config-constructors";
  bool materializePrintConfigs = materializePrintAXI || materializePrintConfigConstructors ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--materialize-print-configs");
  bool materializePrintControlConstructors = materializePrintHostConstructors || materializePrintStreamConstructors || materializePrintConfigConstructors ||
      argc == 7 && llvm::StringRef(argv[6]) == "--materialize-print-control-constructors";
  bool materializePrintControls = materializePrintHosts || materializePrintStreams || materializePrintConfigs || materializePrintControlConstructors ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--materialize-print-controls");
  bool materializePrintTokenConstructors = materializePrintControlConstructors ||
      argc == 7 && llvm::StringRef(argv[6]) == "--materialize-print-token-constructors";
  bool materializePrintTokens = materializePrintControls || materializePrintTokenConstructors ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--materialize-print-tokens");
  bool materializePrintPayloads = (materializePrintTokens && !materializePrintTokenConstructors) ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--materialize-print-payloads");
  bool materializePrintConstructors = materializePrintTokenConstructors ||
      argc == 7 && llvm::StringRef(argv[6]) == "--materialize-print-payload-constructors";
  bool updatePrintBridgeClocks = materializePrintPayloads ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--update-print-bridge-clocks");
  bool wirePrintReset = updatePrintBridgeClocks ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--wire-print-reset");
  bool completePrintSynthesis = wirePrintReset ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--complete-print-synthesis");
  bool wirePrintStubs = completePrintSynthesis ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--wire-print-stubs");
  bool synthesizeAutoCounterStubs =
      wireAutoCounterStubs || (argc == 7 && llvm::StringRef(argv[6]) == "--synthesize-autocounter-print-stubs");
  bool synthesizePrintStubs =
      wirePrintStubs || (argc == 7 && llvm::StringRef(argv[6]) == "--synthesize-print-stubs");
  bool synthesizeAutoCounterPrints =
      synthesizeAutoCounterStubs ||
      (argc == 7 && llvm::StringRef(argv[6]) == "--synthesize-autocounter-printf");
  bool disableAutoCounter =
      argc == 7 && llvm::StringRef(argv[6]) == "--disable-autocounter";
  bool enableSynthPrints = false;
  bool enableSynthAsserts = false;
  bool enableMultiCycleRamModels = false;
  bool enableMultiThreading = false;
  bool compileBaseline =
      argc >= 7 &&
      llvm::StringRef(argv[6]) == "--compile-baseline";
  if ((argc != 6 && !rewriteOutputValids && !addHostControl &&
       !rewriteInputChannel && !rewriteOutputChannel &&
       !rewriteInputsWithOutput && !applyFAMEDefaults &&
       !promotePassthrough && !extractModels && !wrapTop &&
       !updateBridgeClocks &&
       !labelMultiThreaded && !multiThreadFAME5Models && !materializeAutoCounterHosts && !rewriteModelGraph &&
       !threadFAME5Registers && !threadFAME5Memories &&
       !inferDefaultClocks && !exciseChannels && !inferModelPorts &&
       !promoteGroundBridges && !promoteAggregateBridges &&
       !resolveDontTouch && !lowerTypes && !labelSRAMs && !analyzeSRAMChannels && !rewriteSRAMClocks && !rewriteSRAMFAME && !rewriteSRAMTransport && !rewriteSRAMParentFAME && !rewriteSRAMModels && !rewriteSRAMHardware && !wrapRAMModel && !emitAsyncRAM && !materializeRAM && !analyzeAutoCounter && !analyzeAutoILA && !wireILAProbes && !wireILAWrapper &&
       !gateAutoCounter && !gateSelectedAutoCounter && !synthesizeAutoCounterValues && !synthesizeAutoCounterPrints &&
       !synthesizePrintStubs && !materializePrintConstructors && !synthesizeInstrumentationControl && !synthesizeAutoCounterCSV && !addNICLoopbackTokens && !synthesizeNICLoopbackControl && !disableAutoCounter && !compileBaseline) ||
      llvm::StringRef(argv[2]) != "--annotation-file" ||
      llvm::StringRef(argv[4]) != "--output-dir") {
    llvm::errs() << "usage: goldengate-circt input.fir --annotation-file "
                    "input.json --output-dir directory "
                    "[--rewrite-fame-output-valid-from analysis.json | "
                    "--add-fame-host-control-to module | "
                    "--rewrite-fame-input-channel all|channel[,channel...] | "
                    "--rewrite-fame-output-channel channel | "
                    "--rewrite-fame-inputs-with-output all|channel[,channel...] | "
                    "--apply-fame-defaults | --promote-passthrough | "
                    "--rewrite-sram-models | --rewrite-sram-hardware | --extract-models | --wrap-top | --update-bridge-clocks | "
                    "--label-multithreaded-models=on|off | --multi-thread-fame5-models | --materialize-autocounter-hosts | --bind-autocounter-hosts | --bind-autocounter-control | --rewrite-fame-model-graph | --rewrite-fame-model-graph-boundary | --thread-fame5-registers module threads indexPort | --thread-fame5-memories module threads indexPort | "
                    "--infer-default-clocks | "
                    "--excise-channels | --infer-model-ports | "
                    "--promote-ground-bridges | "
                    "--promote-aggregate-bridges | --resolve-dont-touch | "
                    "--label-sram-models | --extract-sram-models | --analyze-sram-channels | --rewrite-sram-clocks | --rewrite-sram-fame | --rewrite-sram-parent-fame | --rewrite-sram-transport | --wrap-ram-model wrapper implementation | --emit-async-ram module | --materialize-ram-model wrapper | --lower-types | --analyze-ila | --wire-ila-probes | --wire-ila-wrapper | --analyze-autocounter | --gate-autocounter-events | "
                    "--gate-selected-autocounter-events | "
                    "--synthesize-autocounter-printf-values | --synthesize-autocounter-printf | --synthesize-autocounter-csv | --synthesize-autocounter-csv-hosts | --synthesize-autocounter-csv-control | --synthesize-instrumentation-control | --synthesize-instrumentation-source-control | --add-nic-loopback-tokens | --add-nic-loopback-control | --synthesize-nic-loopback-control | "
                    "--synthesize-print-stubs | --synthesize-autocounter-print-stubs | "
                    "--wire-print-stubs | --complete-print-synthesis | "
                    "--wire-print-reset | --update-print-bridge-clocks | "
                    "--materialize-print-payloads | --materialize-print-payload-constructors | "
                    "--materialize-print-tokens | --materialize-print-token-constructors | "
                    "--materialize-print-hosts | --materialize-print-host-constructors | "
                    "--bind-print-host-constructors | "
                    "--materialize-print-streams | --materialize-print-stream-constructors | "
                    "--materialize-print-axi | --materialize-print-axi-constructors | "
                    "--materialize-print-configs | --materialize-print-config-constructors | "
                    "--materialize-print-controls | --materialize-print-control-constructors | "
                    "--wire-autocounter-print-stubs | "
                    "--analyze-autocounter-print-clocks | "
                    "--complete-autocounter-print-wiring | "
                    "--synthesize-autocounter-print-channels | "
                    "--complete-autocounter-print-synthesis | "
                    "--wire-autocounter-print-reset | "
                    "--disable-autocounter | --compile-baseline "
                    "[--platform-config config] [--output-filename-base name] [--blackbox-contracts JSON] [--enable-autoila] "
                    "[--host-memory-id-reuse=bits,flight] "
                    "[--control-address-bits=3..63] "
                    "[--enable-synth-prints] [--enable-synth-asserts] [--enable-multicycle-ram-models] [--enable-autocounter-printf | --enable-autocounter-csv] [--enable-multithreading] [--nic-mode=normal|loopback] [--stop-after-print-host-binding [--print-rocket-control-catalog native.mlir] [--map-print-host-tracerv [--map-print-host-tracerv-trigger [--map-print-host-tracerv-queue]]] [--map-print-host-cpu-streams [--map-print-host-control [--map-print-host-responses [--map-print-host-master [--map-print-host-cpu-write-buffer [--map-print-host-cpu-read-buffer [--map-print-host-cpu-response-buffer [--map-print-host-cpu-write-response-buffer [--map-print-host-cpu-port [--map-print-host-fased-tokens [--map-print-host-fased-outstanding [--map-print-host-fased-ingress [--map-print-host-fased-ingress-credits [--map-print-host-fased-ingress-order [--map-print-host-fased-ingress-issue [--map-print-host-fased-ingress-deadlock [--map-print-host-fased-read-buffer [--map-print-host-fased-read-scheduler [--map-print-host-fased-write-egress [--map-print-host-fased-response-releaser [--map-print-host-fased-timing-cycle]]]]]]]]]]]]]]]]]]]]]] "
                    "[--ila-depth count] [--ila-probe-triggers count]]\n";
    return 2;
  }

  llvm::StringRef firPath(argv[1]), annoPath(argv[3]), outputDir(argv[5]);
  llvm::StringRef outputBase = "FireSim-generated";
  llvm::StringRef platformConfig = "BaseXilinxAlveoU250Config";
  bool isF2 = false;
  bool isVitis = false;
  llvm::StringRef preLinkPath = "firesim_top", postLinkPath;
  bool tokenIrrevocabilityAssertions = false;
  bool fasedDRAM = false;
  bool fasedLatencyPipeLLC = false;
  bool fasedLatencyPipe32 = false;
  unsigned fasedDRAMSizeBits = 34;
  unsigned fasedLLCBanks = 1;
  std::optional<goldengate::HostMemoryIDSpaceConstraint> hostIDSpace;
  llvm::StringRef fasedDRAMProfile, memoryFragment;
  unsigned ctrlAddressBits = 25;
  std::optional<unsigned> requestedControlAddressBits;
  unsigned hostMemoryAddressBits = 34;
  bool isVCU118 = false;
  bool isF1 = false;
  unsigned connectedHostMemoryChannels = 1;
  unsigned cpuManagedIDBits = 16;
  unsigned cpuManagedDataBits = 512;
  bool platformHasQSFP = true;
  bool enableAutoILA = false;
  bool enableAutoCounterPrintf = false;
  bool enableAutoCounterCSV = false;
  bool emitDebugSnapshots = !compileBaseline;
  bool stopAfterPrintHostBinding = false;
  bool mapPrintHostCPUStreams = false;
  bool mapPrintHostTracerV = false;
  bool mapPrintHostTracerVTrigger = false;
  bool mapPrintHostTracerVQueue = false;
  bool mapPrintHostControl = false;
  bool mapPrintHostResponses = false;
  bool mapPrintHostMaster = false;
  bool mapPrintHostCPUWriteBuffer = false, mapPrintHostCPUReadBuffer = false;
  bool mapPrintHostCPUResponseBuffer = false, mapPrintHostCPUWriteResponseBuffer = false;
  bool mapPrintHostCPUPort = false, mapPrintHostFASEDTokens = false;
  bool mapPrintHostFASEDOutstanding = false;
  bool mapPrintHostFASEDIngress = false, mapPrintHostFASEDIngressCredits = false;
  bool mapPrintHostFASEDIngressOrder = false, mapPrintHostFASEDIngressIssue = false;
  bool mapPrintHostFASEDIngressDeadlock = false, mapPrintHostFASEDReadBuffer = false;
  bool mapPrintHostFASEDReadScheduler = false;
  bool mapPrintHostFASEDWriteEgress = false;
  bool mapPrintHostFASEDResponseReleaser = false;
  bool mapPrintHostFASEDTimingCycle = false;
  bool mapPrintHostFASEDReadLatency = false;
  bool mapPrintHostFASEDWriteLatency = false;
  bool mapPrintHostFASEDTimingAWQueue = false;
  bool mapPrintHostFASEDWritePairing = false;
  bool mapPrintHostFASEDWriteRetirement = false;
  bool mapPrintHostFASEDWriteAdmission = false;
  bool mapPrintHostFASEDReadAdmission = false;
  bool mapPrintHostFASEDRequestLimits = false;
  bool mapPrintHostFASEDLatencyRegisters = false;
  bool mapPrintHostFASEDFunctionalModelRegister = false;
  bool mapPrintHostFASEDResponseErrors = false;
  bool mapPrintHostFASEDStatistics = false;
  bool mapPrintHostFASEDHistograms = false;
  bool mapPrintHostFASEDMMIOBank = false;
  bool mapPrintHostFASEDControl = false;
  bool compileTimeNICLoopback = false;
  bool nicModeSeen = false;
  llvm::StringRef printRocketControlCatalog;
  llvm::StringRef blackboxContracts;
  goldengate::ILAWrapperOptions ilaOptions;
  if (compileBaseline) {
    bool baseSeen = false, depthSeen = false, triggersSeen = false;
    bool platformSeen = false;
    for (int i = 7; i < argc; ++i) {
      llvm::StringRef option(argv[i]);
      if (option.consume_front("--control-address-bits=")) {
        if (requestedControlAddressBits)
          return fail("duplicate --control-address-bits");
        unsigned bits = 0;
        if (option.empty() || option.getAsInteger(10, bits) || bits < 3 || bits > 63)
          return fail("--control-address-bits requires an integer from3 through63");
        requestedControlAddressBits = bits;
        continue;
      }
      if (option.consume_front("--host-memory-id-reuse=")) {
        if (hostIDSpace) return fail("duplicate --host-memory-id-reuse");
        auto values=option.split(',');unsigned bits=0,flight=0;
        if(values.first.empty()||values.second.empty()||values.first.getAsInteger(10,bits)||
            values.second.getAsInteger(10,flight)||bits>16||!flight||flight>2147483647)
          return fail("--host-memory-id-reuse requires bits,flight: bits zero through16, flight a positive signed32-bit integer");
        hostIDSpace=goldengate::HostMemoryIDSpaceConstraint{bits,flight};continue;
      }
      if (option == "--blackbox-contracts") {
        if (!blackboxContracts.empty() || i + 1 == argc)
          return fail("--blackbox-contracts requires one contract file");
        blackboxContracts = argv[++i];
        continue;
      }
      if (option.consume_front("--debug-snapshot-filter=")) {
        if (option.empty()) return fail("debug snapshot filter must not be empty");
        debugSnapshotFilters.push_back(option.str());continue;
      }
      if (option == "--emit-debug-snapshots") {
        if (emitDebugSnapshots) return fail("duplicate --emit-debug-snapshots");
        emitDebugSnapshots = true;
        continue;
      }
      if (option == "--enable-autoila") {
        if (enableAutoILA) return fail("duplicate --enable-autoila");
        enableAutoILA = true;
        continue;
      }
      if (option == "--enable-synth-asserts") {
        if (enableSynthAsserts) return fail("duplicate --enable-synth-asserts");
        enableSynthAsserts = true;
        continue;
      }
      if (option == "--enable-multicycle-ram-models") {
        if (enableMultiCycleRamModels) return fail("duplicate --enable-multicycle-ram-models");
        enableMultiCycleRamModels = true;
        continue;
      }
      if (option == "--enable-synth-prints") {
        if (enableSynthPrints) return fail("duplicate --enable-synth-prints");
        enableSynthPrints = true;
        continue;
      }
      if (option == "--enable-multithreading") {
        if (enableMultiThreading) return fail("duplicate --enable-multithreading");
        enableMultiThreading = true;
        continue;
      }
      if (option.consume_front("--nic-mode=")) {
        if (nicModeSeen) return fail("duplicate --nic-mode");
        nicModeSeen = true;
        if (option != "normal" && option != "loopback")
          return fail("--nic-mode must be normal or loopback");
        compileTimeNICLoopback = option == "loopback";
        continue;
      }
      if (option == "--enable-autocounter-csv") {
        if (enableAutoCounterCSV) return fail("duplicate --enable-autocounter-csv");
        enableAutoCounterCSV = true;
        continue;
      }
      if (option == "--enable-autocounter-printf") {
        if (enableAutoCounterPrintf) return fail("duplicate --enable-autocounter-printf");
        enableAutoCounterPrintf = true;
        continue;
      }
      if (option == "--stop-after-print-host-binding") {
        if (stopAfterPrintHostBinding)
          return fail("duplicate --stop-after-print-host-binding");
        stopAfterPrintHostBinding = true;
        // Reuse the same constructor and queued-host implementation as the
        // standalone post-FAME binding boundary, without returning at import.
        materializePrintTokens = materializePrintControls =
            materializePrintHosts = bindPrintHostConstructors = true;
        continue;
      }
      if (option == "--map-print-host-fased-read-scheduler") {
        if (mapPrintHostFASEDReadScheduler) return fail("duplicate --map-print-host-fased-read-scheduler");
        mapPrintHostFASEDReadScheduler = true;
        continue;
      }
      if (option == "--map-print-host-fased-response-releaser") {
        if (mapPrintHostFASEDResponseReleaser) return fail("duplicate --map-print-host-fased-response-releaser");
        mapPrintHostFASEDResponseReleaser = true;
        continue;
      }
      if (option == "--map-print-host-fased-timing-cycle") {
        if (mapPrintHostFASEDTimingCycle) return fail("duplicate --map-print-host-fased-timing-cycle");
        mapPrintHostFASEDTimingCycle = true;
        continue;
      }
      if (option == "--map-print-host-fased-read-latency") {
        if (mapPrintHostFASEDReadLatency) return fail("duplicate --map-print-host-fased-read-latency");
        mapPrintHostFASEDReadLatency = true;
        continue;
      }
      if (option == "--map-print-host-fased-write-latency") {
        if (mapPrintHostFASEDWriteLatency) return fail("duplicate --map-print-host-fased-write-latency");
        mapPrintHostFASEDWriteLatency = true;
        continue;
      }
      if (option == "--map-print-host-fased-timing-aw-queue") {
        if (mapPrintHostFASEDTimingAWQueue) return fail("duplicate --map-print-host-fased-timing-aw-queue");
        mapPrintHostFASEDTimingAWQueue = true;
        continue;
      }
      if (option == "--map-print-host-fased-write-pairing") {
        if (mapPrintHostFASEDWritePairing) return fail("duplicate --map-print-host-fased-write-pairing");
        mapPrintHostFASEDWritePairing = true;
        continue;
      }
      if (option == "--map-print-host-fased-write-retirement") {
        if (mapPrintHostFASEDWriteRetirement) return fail("duplicate --map-print-host-fased-write-retirement");
        mapPrintHostFASEDWriteRetirement = true;
        continue;
      }
      if (option == "--map-print-host-fased-write-admission") {
        if (mapPrintHostFASEDWriteAdmission) return fail("duplicate --map-print-host-fased-write-admission");
        mapPrintHostFASEDWriteAdmission = true;
        continue;
      }
      if (option == "--map-print-host-fased-read-admission") {
        if (mapPrintHostFASEDReadAdmission) return fail("duplicate --map-print-host-fased-read-admission");
        mapPrintHostFASEDReadAdmission = true;
        continue;
      }
      if (option == "--map-print-host-fased-request-limits") {
        if (mapPrintHostFASEDRequestLimits) return fail("duplicate --map-print-host-fased-request-limits");
        mapPrintHostFASEDRequestLimits = true;
        continue;
      }
      if (option == "--map-print-host-fased-latency-registers") {
        if (mapPrintHostFASEDLatencyRegisters) return fail("duplicate --map-print-host-fased-latency-registers");
        mapPrintHostFASEDLatencyRegisters = true;
        continue;
      }
      if (option == "--map-print-host-fased-functional-model-register") {
        if (mapPrintHostFASEDFunctionalModelRegister) return fail("duplicate --map-print-host-fased-functional-model-register");
        mapPrintHostFASEDFunctionalModelRegister = true;
        continue;
      }

      if (option == "--map-print-host-fased-response-errors") {
        if (mapPrintHostFASEDResponseErrors) return fail("duplicate --map-print-host-fased-response-errors");
        mapPrintHostFASEDResponseErrors = true;
        continue;
      }
      if (option == "--map-print-host-fased-statistics") {
        if (mapPrintHostFASEDStatistics) return fail("duplicate --map-print-host-fased-statistics");
        mapPrintHostFASEDStatistics = true;
        continue;
      }
      if (option == "--map-print-host-fased-control") {
        if (mapPrintHostFASEDControl) return fail("duplicate --map-print-host-fased-control");
        mapPrintHostFASEDControl = true;
        continue;
      }
      if (option == "--map-print-host-fased-mmio-bank") {
        if (mapPrintHostFASEDMMIOBank) return fail("duplicate --map-print-host-fased-mmio-bank");
        mapPrintHostFASEDMMIOBank = true;
        continue;
      }
      if (option == "--map-print-host-fased-histograms") {
        if (mapPrintHostFASEDHistograms) return fail("duplicate --map-print-host-fased-histograms");
        mapPrintHostFASEDHistograms = true;
        continue;
      }
      if (option == "--map-print-host-fased-write-egress") {
        if (mapPrintHostFASEDWriteEgress) return fail("duplicate --map-print-host-fased-write-egress");
        mapPrintHostFASEDWriteEgress = true;
        continue;
      }
      if (option == "--map-print-host-fased-read-buffer") {
        if (mapPrintHostFASEDReadBuffer) return fail("duplicate --map-print-host-fased-read-buffer");
        mapPrintHostFASEDReadBuffer = true;
        continue;
      }
      if (option == "--map-print-host-fased-ingress-deadlock") {
        if (mapPrintHostFASEDIngressDeadlock) return fail("duplicate --map-print-host-fased-ingress-deadlock");
        mapPrintHostFASEDIngressDeadlock = true;
        continue;
      }
      if (option == "--map-print-host-fased-ingress-issue") {
        if (mapPrintHostFASEDIngressIssue) return fail("duplicate --map-print-host-fased-ingress-issue");
        mapPrintHostFASEDIngressIssue = true;
        continue;
      }
      if (option == "--map-print-host-fased-ingress-order") {
        if (mapPrintHostFASEDIngressOrder) return fail("duplicate --map-print-host-fased-ingress-order");
        mapPrintHostFASEDIngressOrder = true;
        continue;
      }
      if (option == "--map-print-host-fased-ingress-credits") {
        if (mapPrintHostFASEDIngressCredits) return fail("duplicate --map-print-host-fased-ingress-credits");
        mapPrintHostFASEDIngressCredits = true;
        continue;
      }
      if (option == "--map-print-host-fased-ingress") {
        if (mapPrintHostFASEDIngress) return fail("duplicate --map-print-host-fased-ingress");
        mapPrintHostFASEDIngress = true;
        continue;
      }
      if (option == "--map-print-host-fased-outstanding") {
        if (mapPrintHostFASEDOutstanding) return fail("duplicate --map-print-host-fased-outstanding");
        mapPrintHostFASEDOutstanding = true;
        continue;
      }
      if (option == "--map-print-host-fased-tokens") {
        if (mapPrintHostFASEDTokens) return fail("duplicate --map-print-host-fased-tokens");
        mapPrintHostFASEDTokens = true;
        continue;
      }
      if (option == "--map-print-host-cpu-port") {
        if (mapPrintHostCPUPort) return fail("duplicate --map-print-host-cpu-port");
        mapPrintHostCPUPort = true;
        continue;
      }
      if (option == "--map-print-host-cpu-write-response-buffer") {
        if (mapPrintHostCPUWriteResponseBuffer) return fail("duplicate --map-print-host-cpu-write-response-buffer");
        mapPrintHostCPUWriteResponseBuffer = true;
        continue;
      }
      if (option == "--map-print-host-cpu-response-buffer") {
        if (mapPrintHostCPUResponseBuffer) return fail("duplicate --map-print-host-cpu-response-buffer");
        mapPrintHostCPUResponseBuffer = true;
        continue;
      }
      if (option == "--map-print-host-cpu-read-buffer") {
        if (mapPrintHostCPUReadBuffer) return fail("duplicate --map-print-host-cpu-read-buffer");
        mapPrintHostCPUReadBuffer = true;
        continue;
      }
      if (option == "--map-print-host-cpu-write-buffer") {
        if (mapPrintHostCPUWriteBuffer) return fail("duplicate --map-print-host-cpu-write-buffer");
        mapPrintHostCPUWriteBuffer = true;
        continue;
      }
      if (option == "--map-print-host-master") {
        if (mapPrintHostMaster) return fail("duplicate --map-print-host-master");
        mapPrintHostMaster = true;
        continue;
      }
      if (option == "--map-print-host-tracerv-queue") {
        if (mapPrintHostTracerVQueue) return fail("duplicate --map-print-host-tracerv-queue");
        mapPrintHostTracerVQueue = true;
        continue;
      }
      if (option == "--map-print-host-tracerv-trigger") {
        if (mapPrintHostTracerVTrigger) return fail("duplicate --map-print-host-tracerv-trigger");
        mapPrintHostTracerVTrigger = true;
        continue;
      }
      if (option == "--map-print-host-tracerv") {
        if (mapPrintHostTracerV) return fail("duplicate --map-print-host-tracerv");
        mapPrintHostTracerV = true;
        continue;
      }
      if (option == "--map-print-host-responses") {
        if (mapPrintHostResponses) return fail("duplicate --map-print-host-responses");
        mapPrintHostResponses = true;
        continue;
      }
      if (option == "--map-print-host-control") {
        if (mapPrintHostControl) return fail("duplicate --map-print-host-control");
        mapPrintHostControl = true;
        continue;
      }
      if (option == "--map-print-host-cpu-streams") {
        if (mapPrintHostCPUStreams) return fail("duplicate --map-print-host-cpu-streams");
        mapPrintHostCPUStreams = true;
        continue;
      }
      if (i + 1 == argc) return fail("missing value for compiler option: " + option.str());
      llvm::StringRef value(argv[++i]);
      if (option == "--platform-config") {
        if (platformSeen || value.empty())
          return fail("--platform-config requires one nonempty configuration");
        platformSeen = true;
        platformConfig = value;
      } else if (option == "--output-filename-base") {
        if (baseSeen) return fail("duplicate --output-filename-base");
        baseSeen = true;
        outputBase = value;
      } else if (option == "--print-rocket-control-catalog") {
        if (!printRocketControlCatalog.empty() || value.empty())
          return fail("--print-rocket-control-catalog requires one nonempty path");
        printRocketControlCatalog = value;
      } else if (option == "--ila-depth" || option == "--ila-probe-triggers") {
        bool &seen = option == "--ila-depth" ? depthSeen : triggersSeen;
        unsigned count = 0;
        if (seen || value.getAsInteger(10, count) || !count)
          return fail("ILA option requires one positive unsigned integer: " + option.str());
        seen = true;
        (option == "--ila-depth" ? ilaOptions.dataDepth : ilaOptions.probeTriggers) = count;
      } else {
        return fail("unknown compiler option: " + option.str());
      }
    }
    // Golden Gate configurations are executable compiler semantics, including
    // partition extraction before FAME and QSFP platform interfaces. Do not
    // compile a partition recipe as the unpartitioned U250 default.
    llvm::SmallVector<llvm::StringRef> requestedFragments, fragments;
    platformConfig.split(requestedFragments, '_', -1, false);
    for (auto fragment : requestedFragments) {
      if (fragment == "DefaultF2FRFCFS16GBQuadRankConfig") {
        fragments.push_back("FRFCFS16GBQuadRank");
        fragments.push_back("DefaultF2Config");
      } else if (fragment == "DefaultF2FRFCFS64GBQuadRankConfig") {
        fragments.push_back("FRFCFS64GBQuadRank");
        fragments.push_back("DefaultF2Config");
      } else if (fragment == "DefaultF2LLCConfig") {
        fragments.push_back("FRFCFS64GBQuadRankLLC4MB");
        fragments.push_back("DefaultF2Config");
      } else {
        fragments.push_back(fragment);
      }
    }
    bool hasPlatformBase = false;
    for (auto fragment : fragments) {
      if (fragment == "BaseXilinxAlveoU250Config" ||
          fragment == "BaseXilinxAlveoU200Config" ||
          fragment == "BaseXilinxAlveoU280Config" ||
          fragment == "BaseCorigineMimicTurboGTConfig" ||
          fragment == "BaseXilinxAlveoV80Config" ||
          fragment == "BaseNitefuryConfig" ||
          fragment == "BaseXilinxVCU118Config" ||
          fragment == "BaseF1Config" ||
          fragment == "BaseVitisConfig" ||
          fragment == "BaseF2Config" || fragment == "DefaultF2Config") {
        if (hasPlatformBase) return fail("duplicate or conflicting base compiler configuration");
        hasPlatformBase = true;
        isF2 = fragment == "BaseF2Config" || fragment == "DefaultF2Config";
        isVitis = fragment == "BaseVitisConfig";
        if (isF2)
          hostMemoryAddressBits = 36;
        if (fragment == "BaseCorigineMimicTurboGTConfig")
          hostMemoryAddressBits = 33;
        platformHasQSFP = !isF2 && !isVitis;
        if (isVitis) preLinkPath = postLinkPath = "";
        if (fragment == "BaseNitefuryConfig") {
          hostMemoryAddressBits = 30;
          cpuManagedIDBits = 4;
          cpuManagedDataBits = 128;
          platformHasQSFP = false;
          preLinkPath = "firesim_top";
          postLinkPath = "Top_i/firesim_wrapper_0/inst/firesim_top";
        }
        if (fragment == "BaseXilinxAlveoV80Config") {
          hostMemoryAddressBits = 35;
          cpuManagedIDBits = 6;
          platformHasQSFP = false;
        }
        if (fragment == "BaseXilinxVCU118Config") {
          isVCU118 = true;
          cpuManagedIDBits = 4;
          platformHasQSFP = false;
          preLinkPath = "partition/firesim_top";
          postLinkPath = "partition_wrapper/partition/firesim_top";
        }
        if (fragment == "BaseF1Config") {
          isF1 = true;
          platformHasQSFP = false;
          preLinkPath = "firesim_top";
          postLinkPath = "WRAPPER_INST/CL/firesim_top";
        }
        // U200/U280 inherit U250's single-channel AXI and QSFP geometry,
        // but PlatformShim places both constraints under the block design.
        if (fragment == "BaseXilinxAlveoU200Config" ||
            fragment == "BaseXilinxAlveoU280Config")
          preLinkPath = postLinkPath = "design_1_i/firesim_wrapper_0/inst/firesim_top";
        // midas.F2Config uses CtrlNastiKey(32,32,12); U250 inherits
        // F1Config's (32,25,12). Propagate the actual address width through
        // every widget, decoder and platform boundary.
        ctrlAddressBits = isVitis ? 12 : isF2 ? 32 : 25;
      } else if (fragment == "LBP32R32W" || fragment == "LBP32R32WLLC4MB" ||
                 fragment == "FCFS8GBQuadRank" ||
                 fragment == "FCFS8GBQuadRankLLC4MB" ||
                 fragment == "FRFCFS8GBQuadRank" ||
                 fragment == "FRFCFS8GBQuadRankLLC4MB" ||
                 fragment == "FRFCFS64GBQuadRank" ||
                 fragment == "FRFCFS64GBQuadRankLLC4MB" ||
                 fragment == "FRFCFS64GBQuadRankBankedLLC4MB" ||
                 fragment == "FRFCFS16GBQuadRankBankedLLC4MB" ||
                 fragment == "FCFS16GBQuadRankLLC4MB" ||
                 fragment == "FRFCFS16GBQuadRankLLC4MB" ||
                 fragment == "FRFCFS16GBQuadRank" ||
                 fragment == "FCFS16GBQuadRank") {
        if (!memoryFragment.empty())
          return fail(memoryFragment == fragment
                          ? "duplicate " + fragment.str() +
                                " compiler configuration"
                          : "conflicting memory compiler configurations");
        memoryFragment = fragment;
        fasedLatencyPipe32 = fragment.starts_with("LBP32R32W");
        fasedLatencyPipeLLC = fragment == "LBP32R32WLLC4MB";
        fasedDRAM = !fasedLatencyPipe32;
        fasedDRAMProfile = fasedLatencyPipe32 ? ""
            : fragment.starts_with("FCFS")
                ? (fragment.ends_with("LLC4MB") ? "fcfs-llc" : "fcfs")
                : (fragment.ends_with("LLC4MB") ? "frfcfs-llc" : "frfcfs");
        fasedLLCBanks = fragment.contains("BankedLLC") ? 2 : 1;
        fasedDRAMSizeBits = fragment.contains("8GB") ? 33
                            : fragment.contains("64GB") ? 36 : 34;
      } else if (fragment == "WithSynthAsserts") {
        enableSynthAsserts = true;
      } else if (fragment == "WithMultiCycleRamModels" ||
                 fragment == "MCRams") {
        enableMultiCycleRamModels = true;
      } else if (fragment == "WithPrintfSynthesis") {
        enableSynthPrints = true;
      } else if (fragment == "WithAutoCounter") {
        enableAutoCounterCSV = true;
      } else if (fragment == "WithAutoCounterPrintf") {
        enableAutoCounterPrintf = true;
        enableSynthPrints = true;
      } else if (fragment == "MTModels" ||
                 fragment == "WithModelMultiThreading") {
        enableMultiThreading = true;
      } else if (fragment == "WithAutoILA") {
        enableAutoILA = true;
      } else if (fragment.consume_front("ILADepth")) {
        unsigned depth = 0;
        if (fragment.getAsInteger(10, depth) || !depth)
          return fail("invalid ILA depth compiler configuration");
        if (!depthSeen) ilaOptions.dataDepth = depth;
      } else {
        return fail("unsupported Golden Gate platform configuration '" +
                    platformConfig.str() + "': partition/QSFP and other compiler fragments must be ported before replay");
      }
    }
    if (!hasPlatformBase)
      return fail("Golden Gate platform configuration requires a supported base platform configuration");
  }
  // DDR timing operates on guest requests. Physical memory and PCIe geometry
  // are carried independently through the host adapters; ctrlAddressBits
  // supplies each platform's control address width.
  // Apply this after parsing the platform base so argument ordering cannot
  // replace an explicit CtrlNastiKey override with the platform default.
  if (requestedControlAddressBits) ctrlAddressBits = *requestedControlAddressBits;
  if (enableAutoCounterCSV && enableAutoCounterPrintf)
    return fail("AutoCounter CSV and printf implementations are mutually exclusive");
  // WithAutoCounterPrintf also enables SynthPrints in the Scala configuration.
  // Source selection is independent of the optional diagnostic stopping point.
  enableSynthPrints |= enableAutoCounterPrintf || stopAfterPrintHostBinding;
  // Explicit diagnostic stopping points retain their historical snapshots.
  emitDebugSnapshots |= stopAfterPrintHostBinding || !debugSnapshotFilters.empty();
  if (!printRocketControlCatalog.empty() && !stopAfterPrintHostBinding)
    return fail("--print-rocket-control-catalog requires --stop-after-print-host-binding");
  if (mapPrintHostTracerVQueue && !mapPrintHostTracerVTrigger)
    return fail("--map-print-host-tracerv-queue requires --map-print-host-tracerv-trigger");
  if (mapPrintHostTracerVTrigger && !mapPrintHostTracerV)
    return fail("--map-print-host-tracerv-trigger requires --map-print-host-tracerv");
  if (mapPrintHostTracerV && !stopAfterPrintHostBinding)
    return fail("--map-print-host-tracerv requires --stop-after-print-host-binding");
  if (mapPrintHostTracerV && mapPrintHostCPUStreams && !mapPrintHostTracerVQueue)
    return fail("Print TracerV CPU allocation requires --map-print-host-tracerv-queue");
  if (mapPrintHostCPUStreams && !stopAfterPrintHostBinding)
    return fail("--map-print-host-cpu-streams requires --stop-after-print-host-binding");
  if (mapPrintHostControl && !mapPrintHostCPUStreams)
    return fail("--map-print-host-control requires --map-print-host-cpu-streams");
  if (mapPrintHostResponses && !mapPrintHostControl)
    return fail("--map-print-host-responses requires --map-print-host-control");
  if (mapPrintHostMaster && !mapPrintHostResponses)
    return fail("--map-print-host-master requires --map-print-host-responses");
  if (mapPrintHostCPUWriteBuffer && !mapPrintHostMaster)
    return fail("--map-print-host-cpu-write-buffer requires --map-print-host-master");
  if (mapPrintHostCPUReadBuffer && !mapPrintHostCPUWriteBuffer)
    return fail("--map-print-host-cpu-read-buffer requires --map-print-host-cpu-write-buffer");
  if (mapPrintHostCPUResponseBuffer && !mapPrintHostCPUReadBuffer)
    return fail("--map-print-host-cpu-response-buffer requires --map-print-host-cpu-read-buffer");
  if (mapPrintHostCPUWriteResponseBuffer && !mapPrintHostCPUResponseBuffer)
    return fail("--map-print-host-cpu-write-response-buffer requires --map-print-host-cpu-response-buffer");
  if (mapPrintHostFASEDReadScheduler && !mapPrintHostFASEDReadBuffer)
    return fail("--map-print-host-fased-read-scheduler requires --map-print-host-fased-read-buffer");
  if (mapPrintHostFASEDResponseReleaser && !mapPrintHostFASEDWriteEgress)
    return fail("--map-print-host-fased-response-releaser requires --map-print-host-fased-write-egress");
  if (mapPrintHostFASEDTimingCycle && !mapPrintHostFASEDResponseReleaser)
    return fail("--map-print-host-fased-timing-cycle requires --map-print-host-fased-response-releaser");
  if (mapPrintHostFASEDReadLatency && !mapPrintHostFASEDTimingCycle)
    return fail("--map-print-host-fased-read-latency requires --map-print-host-fased-timing-cycle");
  if (mapPrintHostFASEDWriteLatency && !mapPrintHostFASEDReadLatency)
    return fail("--map-print-host-fased-write-latency requires --map-print-host-fased-read-latency");
  if (mapPrintHostFASEDTimingAWQueue && !mapPrintHostFASEDWriteLatency)
    return fail("--map-print-host-fased-timing-aw-queue requires --map-print-host-fased-write-latency");
  if (mapPrintHostFASEDWritePairing && !mapPrintHostFASEDTimingAWQueue)
    return fail("--map-print-host-fased-write-pairing requires --map-print-host-fased-timing-aw-queue");
  if (mapPrintHostFASEDWriteRetirement && !mapPrintHostFASEDWritePairing)
    return fail("--map-print-host-fased-write-retirement requires --map-print-host-fased-write-pairing");
  if (mapPrintHostFASEDWriteAdmission && !mapPrintHostFASEDWriteRetirement)
    return fail("--map-print-host-fased-write-admission requires --map-print-host-fased-write-retirement");
  if (mapPrintHostFASEDReadAdmission && !mapPrintHostFASEDWriteAdmission)
    return fail("--map-print-host-fased-read-admission requires --map-print-host-fased-write-admission");
  if (mapPrintHostFASEDRequestLimits && !mapPrintHostFASEDReadAdmission)
    return fail("--map-print-host-fased-request-limits requires --map-print-host-fased-read-admission");
  if (mapPrintHostFASEDLatencyRegisters && !mapPrintHostFASEDRequestLimits)
    return fail("--map-print-host-fased-latency-registers requires --map-print-host-fased-request-limits");
  if (mapPrintHostFASEDFunctionalModelRegister && !mapPrintHostFASEDLatencyRegisters)
    return fail("--map-print-host-fased-functional-model-register requires --map-print-host-fased-latency-registers");
  if (mapPrintHostFASEDResponseErrors && !mapPrintHostFASEDFunctionalModelRegister)
    return fail("--map-print-host-fased-response-errors requires --map-print-host-fased-functional-model-register");
  if (mapPrintHostFASEDStatistics && !mapPrintHostFASEDResponseErrors)
    return fail("--map-print-host-fased-statistics requires --map-print-host-fased-response-errors");
  if (mapPrintHostFASEDControl && !mapPrintHostFASEDMMIOBank)
    return fail("--map-print-host-fased-control requires --map-print-host-fased-mmio-bank");
  if (mapPrintHostFASEDMMIOBank && !mapPrintHostFASEDHistograms)
    return fail("--map-print-host-fased-mmio-bank requires --map-print-host-fased-histograms");
  if (mapPrintHostFASEDHistograms && !mapPrintHostFASEDStatistics)
    return fail("--map-print-host-fased-histograms requires --map-print-host-fased-statistics");
  if (mapPrintHostFASEDWriteEgress && !mapPrintHostFASEDReadScheduler)
    return fail("--map-print-host-fased-write-egress requires --map-print-host-fased-read-scheduler");
  if (mapPrintHostFASEDReadBuffer && !mapPrintHostFASEDIngressDeadlock)
    return fail("--map-print-host-fased-read-buffer requires --map-print-host-fased-ingress-deadlock");
  if (mapPrintHostFASEDIngressDeadlock && !mapPrintHostFASEDIngressIssue)
    return fail("--map-print-host-fased-ingress-deadlock requires --map-print-host-fased-ingress-issue");
  if (mapPrintHostFASEDIngressIssue && !mapPrintHostFASEDIngressOrder)
    return fail("--map-print-host-fased-ingress-issue requires --map-print-host-fased-ingress-order");
  if (mapPrintHostFASEDIngressOrder && !mapPrintHostFASEDIngressCredits)
    return fail("--map-print-host-fased-ingress-order requires --map-print-host-fased-ingress-credits");
  if (mapPrintHostFASEDIngressCredits && !mapPrintHostFASEDIngress)
    return fail("--map-print-host-fased-ingress-credits requires --map-print-host-fased-ingress");
  if (mapPrintHostFASEDIngress && !mapPrintHostFASEDOutstanding)
    return fail("--map-print-host-fased-ingress requires --map-print-host-fased-outstanding");
  if (mapPrintHostFASEDOutstanding && !mapPrintHostFASEDTokens)
    return fail("--map-print-host-fased-outstanding requires --map-print-host-fased-tokens");
  if (mapPrintHostFASEDTokens && !mapPrintHostCPUPort)
    return fail("--map-print-host-fased-tokens requires --map-print-host-cpu-port");
  if (mapPrintHostCPUPort && !mapPrintHostCPUWriteResponseBuffer)
    return fail("--map-print-host-cpu-port requires --map-print-host-cpu-write-response-buffer");
  if (compileBaseline && !emitDebugSnapshots)
    llvm::outs() << "Intermediate MLIR snapshots disabled; use --emit-debug-snapshots to retain the MLIR paths named in stage diagnostics.\n";
  ilaOptions.outputBaseFilename = outputBase.str();
  if (auto error = llvm::sys::fs::create_directories(outputDir))
    return fail("cannot create output directory: " + error.message());

  llvm::SourceMgr sourceMgr;
  auto firBuffer = llvm::MemoryBuffer::getFile(firPath);
  if (!firBuffer)
    return fail("cannot read FIRRTL file: " + firPath.str());
  sourceMgr.AddNewSourceBuffer(std::move(*firBuffer), llvm::SMLoc());
  auto annoBuffer = llvm::MemoryBuffer::getFile(annoPath);
  if (!annoBuffer)
    return fail("cannot read annotation file: " + annoPath.str());
  auto annotationBufferID =
      sourceMgr.AddNewSourceBuffer(std::move(*annoBuffer), llvm::SMLoc());

  mlir::DialectRegistry registry;
  registry.insert<FIRRTLDialect, chirrtl::CHIRRTLDialect, hw::HWDialect>();
  mlir::MLIRContext context(registry);
  mlir::DefaultTimingManager timer;
  auto scope = timer.getRootScope();
  FIRParserOptions options;
  options.numAnnotationFiles = 1;
  auto module = importFIRFile(sourceMgr, &context, scope, options);
  if (!module || mlir::failed(mlir::verify(*module)))
    return fail("FIRRTL/annotation import failed");

  CircuitOp circuit;
  module->walk([&](CircuitOp op) { circuit = op; });
  if (!circuit)
    return fail("input did not produce a firrtl.circuit");
  // Native Chipyard CHIRRTL embeds the same annotation array that it writes
  // to the sidecar. Normalize that mirrored handoff before any GG transform.
  // Remove only a complete matching second copy; intentional duplicates within
  // either array, or distinct embedded/sidecar payloads, remain untouched.
  auto deduplicateMirroredAnnotations = [&](size_t externalCount) {
    auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
    if (!raw || !externalCount || raw.size() != 2 * externalCount ||
        !llvm::equal(raw.getValue().take_front(externalCount),
                     raw.getValue().drop_front(externalCount)))
      return false;
    circuit->setAttr("rawAnnotations", ArrayAttr::get(
        &context, raw.getValue().take_front(externalCount)));
    return true;
  };
  bool deduplicatedEmbeddedAnnotations = false;
  if (sourceMgr.getMemoryBuffer(1)->getBuffer().contains("%[")) {
    auto sidecar = llvm::json::parse(
        sourceMgr.getMemoryBuffer(annotationBufferID)->getBuffer());
    if (!sidecar || !sidecar->getAsArray())
      return fail("annotation file must contain a JSON array");
    deduplicatedEmbeddedAnnotations =
        deduplicateMirroredAnnotations(sidecar->getAsArray()->size());
  }
  const std::string originalTargetName = circuit.getName().str();
  if (!blackboxContracts.empty()) {
    std::string error;
    if (failed(goldengate::installExternalDependencyContracts(circuit, blackboxContracts, error)))
      return fail("external module dependencies: " + error);
  } else if (compileBaseline || rewriteModelGraph) {
    std::string error;
    if (failed(goldengate::installKnownExternalDependencyContracts(circuit, error)))
      return fail("known external module dependencies: " + error);
  }
  bool hasHostMemory = false;
  if (auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations"))
    for (auto a:raw) if (auto row=dyn_cast<DictionaryAttr>(a))
      if (auto widget=row.getAs<StringAttr>("widgetClass"))
        hasHostMemory |= widget.getValue() == "midas.models.FASEDMemoryTimingModel";
  if (compileBaseline)
    circuit->setAttr("goldengate.hostMemoryEnabled",BoolAttr::get(&context,hasHostMemory));
  if(compileBaseline&&hostIDSpace) {
    if(hasHostMemory&&hostIDSpace->idBits>(isVCU118?6u:16u))
      return fail("host ID reuse indexed bits exceed the physical platform ID width");
    OpBuilder b(&context);
    circuit->setAttr("goldengate.hostMemoryIDReuse",b.getDictionaryAttr({
      b.getNamedAttr("idBits",b.getI32IntegerAttr(hostIDSpace->idBits)),
      b.getNamedAttr("maxFlight",b.getI32IntegerAttr(hostIDSpace->maxFlight))}));
  }
  if(compileBaseline&&(isVCU118||isF1)) {
    std::string error;
    if (!hasHostMemory) {
      connectedHostMemoryChannels=0;hostMemoryAddressBits=isF1?34:31;
    } else if(failed(goldengate::selectHostMemoryChannels(circuit,isF1?4:2,isF1?34:31,
        connectedHostMemoryChannels,hostMemoryAddressBits,error)))
      return fail(std::string(isF1?"F1":"VCU118")+" host memory allocation: "+error);
    auto set=[&](StringRef name,unsigned value) {
      circuit->setAttr(name,IntegerAttr::get(IntegerType::get(&context,32),value));
    };
    set("goldengate.hostMemoryChannels",isF1?4:2);
    set("goldengate.hostMemoryConnectedChannels",connectedHostMemoryChannels);
    set("goldengate.hostMemoryChannelAddressBits",isF1?34:31);
    set("goldengate.hostMemoryIDBits",isF1?16:6);
    if(isF1)circuit->setAttr("goldengate.platformHasPCIM",BoolAttr::get(&context,true));
  }
  if (compileBaseline)
    circuit->setAttr("goldengate.hostMemoryAddressBits",
                     IntegerAttr::get(IntegerType::get(&context, 32), hostMemoryAddressBits));
  if (compileBaseline) {
    circuit->setAttr("goldengate.cpuManagedIDBits",
                     IntegerAttr::get(IntegerType::get(&context, 32), cpuManagedIDBits));
    if (cpuManagedDataBits != 512)
      circuit->setAttr("goldengate.cpuManagedDataBits",
                       IntegerAttr::get(IntegerType::get(&context, 32), cpuManagedDataBits));
    circuit->setAttr("goldengate.platformHasQSFP",
                     BoolAttr::get(&context, platformHasQSFP));
  }
  if (compileBaseline && tokenIrrevocabilityAssertions)
    circuit->setAttr("goldengate.tokenIrrevocabilityAssertions",
                     BoolAttr::get(&context, true));
  // Platform capacity must precede early allocation and all functional queues.
  // maxFlight caps this capacity; it does not identify the platform model.
  if (compileBaseline)
    circuit->setAttr(
        "goldengate.fasedBaseCapacity",
        IntegerAttr::get(IntegerType::get(&context, 32),
                         fasedLatencyPipe32 || (fasedDRAM && fasedDRAMProfile != "fcfs" &&
                                               fasedDRAMProfile != "fcfs-llc") ? 32 : 16));
  if (compileBaseline && fasedLatencyPipe32)
    circuit->setAttr("goldengate.fasedMemoryModel",
                     StringAttr::get(&context, fasedLatencyPipeLLC ? "latency-pipe-llc" : "latency-pipe"));
  if (compileBaseline && fasedDRAM)
    circuit->setAttr("goldengate.fasedDRAMProfile",
                     StringAttr::get(&context, fasedDRAMProfile));
  if (compileBaseline && fasedDRAM && fasedLLCBanks != 1)
    circuit->setAttr("goldengate.fasedLLCBanks",
                     IntegerAttr::get(IntegerType::get(&context,32),fasedLLCBanks));
  if (compileBaseline && fasedDRAM && fasedDRAMSizeBits != 34)
    circuit->setAttr("goldengate.fasedDRAMSizeBits",
                     IntegerAttr::get(IntegerType::get(&context, 32), fasedDRAMSizeBits));

  auto emitPrintPayloadBoundary = [&]() -> int {
    std::string error;
    llvm::SmallVector<FModuleOp> payloads;
    if (failed(goldengate::materializePrintBridgePayloads(circuit, payloads, error)))
      return fail("PrintBridge payload materialization: " + error);
    llvm::SmallVector<FModuleOp> stages;
    if (materializePrintTokens &&
        failed(goldengate::materializePrintBridgeTokenStages(circuit, payloads, stages, error)))
      return fail("PrintBridge token stage materialization: " + error);
    llvm::SmallVector<FModuleOp> controls;
    if (materializePrintControls &&
        failed(goldengate::materializePrintBridgeControls(circuit, payloads, stages, controls, error)))
      return fail("PrintBridge control materialization: " + error);
    llvm::SmallVector<FModuleOp> streams;
    if (materializePrintStreams && failed(goldengate::materializePrintBridgeStreams(
          circuit, controls, streams, error)))
      return fail("PrintBridge stream materialization: " + error);
    llvm::SmallVector<FModuleOp> configs;
    if (materializePrintConfigs &&
        failed(goldengate::materializePrintBridgeConfigs(circuit, controls, configs, error)))
      return fail("PrintBridge config materialization: " + error);
    llvm::SmallVector<FModuleOp> axi;
    if (materializePrintAXI && failed(goldengate::materializePrintBridgeAXIControls(
          circuit, configs, ctrlAddressBits, 12, axi, error)))
      return fail("PrintBridge AXI materialization: " + error);
    llvm::SmallVector<FModuleOp> hosts;
    if (materializePrintHosts && failed(goldengate::materializePrintBridgeHosts(
          circuit, controls, ctrlAddressBits, 12, hosts, error)))
      return fail("PrintBridge host materialization: " + error);
    if (bindPrintHostConstructors) {
      if (failed(goldengate::bindPrintBridgeHosts(circuit, hosts, error)))
        return fail("PrintBridge post-FAME host binding: " + error);
      if (!printRocketControlCatalog.empty()) {
        auto catalog = mlir::parseSourceFile<mlir::ModuleOp>(printRocketControlCatalog, &context);
        if (!catalog || std::distance(catalog->getOps<CircuitOp>().begin(),
                                     catalog->getOps<CircuitOp>().end()) != 1)
          return fail("Print Rocket control catalog must contain one CIRCT FIRRTL circuit");
        auto source = *catalog->getOps<CircuitOp>().begin();
        if (failed(goldengate::importRocketControlCatalog(circuit, source, error)))
          return fail("Print Rocket control catalog import: " + error);
        llvm::outs() << "Imported native Rocket register-bank dependency closure for Print host assembly\n";
      }
      if (mapPrintHostTracerV) {
        if (failed(goldengate::bindPrintBridgeTracerV(circuit, error)))
          return fail("Print TracerV token binding: " + error);
        llvm::outs() << "Bound twelve live Rocket TracerV tokens beside queued Print hosts\n";
      }
      if (mapPrintHostTracerVTrigger) {
        if (failed(goldengate::addTracerVTriggerConfig(circuit, error)))
          return fail("Print TracerV trigger binding: " + error);
        llvm::outs() << "Attached native fifteen-word TracerV trigger bank beside queued Print hosts\n";
      }
      if (mapPrintHostTracerVQueue) {
        if (mapPrintHostControl && failed(goldengate::mapPrintBridgeTracerVControl(circuit, error)))
          return fail("Print TracerV AXI control binding: " + error);
        if (failed(goldengate::attachTracerVStreamQueue(circuit,
                mapPrintHostControl ? "GGTracerVBridgeControlWrapper" : "GGTracerVTriggerWrapper",
                "GGPrintTracerVStreamQueueWrapper", error)))
          return fail("Print TracerV stream queue binding: " + error);
        llvm::outs() << "Buffered live TracerV stream with 6144 native entries beside queued Print hosts\n";
      }
      if (failed(mlir::verify(*module)))
        return fail("PrintBridge host binding produced invalid FIRRTL IR");
      std::string printHeader;
      if (failed(goldengate::preparePrintBridgeDecoderHeader(circuit, hosts, printHeader, error)))
        return fail("PrintBridge decoder header: " + error);
      llvm::SmallString<256> printHeaderPath(outputDir);
      llvm::sys::path::append(printHeaderPath, "print-bridge-decoders.h");
      std::error_code headerEC;
      llvm::raw_fd_ostream decoderHeader(printHeaderPath, headerEC);
      if (headerEC) return fail("cannot write Print decoder header: " + headerEC.message());
      decoderHeader << printHeader; decoderHeader.close();
      llvm::SmallString<256> boundIR(outputDir), boundFIR(outputDir), boundAnnos(outputDir);
      llvm::sys::path::append(boundIR, "post-print-host-binding.mlir");
      llvm::sys::path::append(boundFIR, "post-print-host-binding.fir");
      llvm::sys::path::append(boundAnnos, "post-print-host-binding-all.json");
      std::error_code ec;
      llvm::raw_fd_ostream ir(boundIR, ec);
      if (ec) return fail("cannot write PrintBridge binding MLIR: " + ec.message());
      module->print(ir); ir << '\n'; ir.close();
      // A complete lowered target contains multibit_mux operations that the
      // FIR text exporter cannot represent. Keep that boundary in MLIR for
      // CIRCT's backend; compact binding fixtures can also export FIR text.
      if (!stopAfterPrintHostBinding) {
        llvm::raw_fd_ostream fir(boundFIR, ec);
        if (ec || failed(exportFIRFile(*module, fir, std::nullopt, exportFIRVersion)))
          return fail("cannot export PrintBridge binding FIRRTL");
      }
      if (failed(goldengate::emitAllAnnotations(circuit, boundAnnos, error)))
        return fail("cannot export PrintBridge binding annotations: " + error);
      if (stopAfterPrintHostBinding) {
        llvm::SmallString<256> boundRTL(outputDir);
        llvm::sys::path::append(boundRTL, "post-print-host-binding.sv");
        if (failed(goldengate::emitSimulatorRTL(*module, firPath, boundRTL, error)))
          return fail("PrintBridge binding RTL: " + error);
      }
      llvm::outs() << "Bound " << hosts.size() << " queued PrintBridge hosts to post-FAME tokens in " << boundIR << '\n';
      if (mapPrintHostCPUStreams) {
        // Preserve Scala stream order: the live buffered TracerV source precedes
        // Print hosts, with one matching occupancy register per source.
        auto allocated = mapPrintHostTracerVQueue ?
            goldengate::mapPrintBridgeRocketCPUStreams(circuit, error) :
            goldengate::mapPrintBridgeCPUStreams(circuit, {}, {}, error);
        if (failed(allocated))
          return fail("PrintBridge CPU stream allocation: " + error);
        llvm::SmallString<256> cpuIR(outputDir), cpuRTL(outputDir), cpuAnnos(outputDir);
        llvm::sys::path::append(cpuIR, "post-print-cpu-streams.mlir");
        llvm::sys::path::append(cpuRTL, "post-print-cpu-streams.sv");
        llvm::sys::path::append(cpuAnnos, "post-print-cpu-streams-all.json");
        llvm::raw_fd_ostream cpuOut(cpuIR, ec);
        if (ec) return fail("cannot write Print CPU stream MLIR: " + ec.message());
        module->print(cpuOut); cpuOut << '\n'; cpuOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, cpuAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, cpuRTL, error)))
          return fail("PrintBridge CPU stream output: " + error);
        llvm::outs() << "Mapped bound Print queues to native CPU AXI reads and count MCR in " << cpuIR << '\n';
      }
      if (mapPrintHostControl) {
        if (failed(goldengate::mapPrintBridgeControlDispatch(circuit, error)))
          return fail("PrintBridge control dispatch: " + error);
        llvm::SmallString<256> controlIR(outputDir), controlRTL(outputDir), controlAnnos(outputDir);
        llvm::sys::path::append(controlIR, "post-print-control-dispatch.mlir");
        llvm::sys::path::append(controlRTL, "post-print-control-dispatch.sv");
        llvm::sys::path::append(controlAnnos, "post-print-control-dispatch-all.json");
        llvm::raw_fd_ostream controlOut(controlIR, ec);
        if (ec) return fail("cannot write Print control dispatch MLIR: " + ec.message());
        module->print(controlOut); controlOut << '\n'; controlOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, controlAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, controlRTL, error)))
          return fail("PrintBridge control dispatch output: " + error);
        llvm::outs() << "Mapped Print configuration and CPU count banks to native MMIO dispatch in " << controlIR << '\n';
      }
      if (mapPrintHostResponses) {
        if (failed(goldengate::mapPrintBridgeControlResponses(circuit, error)))
          return fail("PrintBridge control responses: " + error);
        llvm::SmallString<256> responseIR(outputDir), responseRTL(outputDir), responseAnnos(outputDir);
        llvm::sys::path::append(responseIR, "post-print-control-responses.mlir");
        llvm::sys::path::append(responseRTL, "post-print-control-responses.sv");
        llvm::sys::path::append(responseAnnos, "post-print-control-responses-all.json");
        llvm::raw_fd_ostream responseOut(responseIR, ec);
        if (ec) return fail("cannot write Print control response MLIR: " + ec.message());
        module->print(responseOut); responseOut << '\n'; responseOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, responseAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, responseRTL, error)))
          return fail("PrintBridge control response output: " + error);
        llvm::outs() << "Bound Print and CPU count B/R responses to native arbiters and ID trackers in " << responseIR << '\n';
      }
      if (mapPrintHostMaster) {
        if (failed(goldengate::bindControlMaster(circuit, "GGControlWriteTrackerWrapper", error)))
          return fail("PrintBridge control master: " + error);
        if (failed(mlir::verify(*module)))
          return fail("PrintBridge control master produced invalid FIRRTL IR");
        std::string allocatedHeader;
        if (failed(goldengate::preparePrintBridgeAllocatedHeader(circuit, hosts, allocatedHeader, error)))
          return fail("PrintBridge allocated driver header: " + error);
        llvm::SmallString<256> allocatedPath(outputDir);
        llvm::sys::path::append(allocatedPath, "print-bridge-allocated.const.h");
        llvm::raw_fd_ostream allocatedOut(allocatedPath, ec);
        if (ec) return fail("cannot write Print allocated header: " + ec.message());
        allocatedOut << allocatedHeader; allocatedOut.close();
        llvm::SmallString<256> masterIR(outputDir), masterRTL(outputDir), masterAnnos(outputDir);
        llvm::sys::path::append(masterIR, "post-print-control-master.mlir");
        llvm::sys::path::append(masterRTL, "post-print-control-master.sv");
        llvm::sys::path::append(masterAnnos, "post-print-control-master-all.json");
        llvm::raw_fd_ostream masterOut(masterIR, ec);
        if (ec) return fail("cannot write Print control master MLIR: " + ec.message());
        module->print(masterOut); masterOut << '\n'; masterOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, masterAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, masterRTL, error)))
          return fail("PrintBridge control master output: " + error);
        llvm::outs() << "Bound selected Print MMIO to the native U250 control master in " << masterIR << '\n';
      }
      if (mapPrintHostCPUWriteBuffer) {
        if (failed(goldengate::mapPrintBridgeCPUStreamWriteBuffer(circuit, hosts, error)))
          return fail("PrintBridge CPU AW/W buffers: " + error);
        llvm::SmallString<256> writeIR(outputDir), writeRTL(outputDir), writeAnnos(outputDir);
        llvm::sys::path::append(writeIR, "post-print-cpu-write-buffer.mlir");
        llvm::sys::path::append(writeRTL, "post-print-cpu-write-buffer.sv");
        llvm::sys::path::append(writeAnnos, "post-print-cpu-write-buffer-all.json");
        llvm::raw_fd_ostream writeOut(writeIR, ec);
        if (ec) return fail("cannot write Print CPU AW/W MLIR: " + ec.message());
        module->print(writeOut); writeOut << '\n'; writeOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, writeAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, writeRTL, error)))
          return fail("PrintBridge CPU AW/W output: " + error);
        llvm::outs() << "Buffered selected Print CPU AW/W with independent depth-two native queues in " << writeIR << '\n';
      }
      if (mapPrintHostCPUReadBuffer) {
        if (failed(goldengate::mapPrintBridgeCPUStreamReadBuffer(circuit, hosts, error)))
          return fail("PrintBridge CPU AR buffer: " + error);
        llvm::SmallString<256> readIR(outputDir), readRTL(outputDir), readAnnos(outputDir);
        llvm::sys::path::append(readIR, "post-print-cpu-read-buffer.mlir");
        llvm::sys::path::append(readRTL, "post-print-cpu-read-buffer.sv");
        llvm::sys::path::append(readAnnos, "post-print-cpu-read-buffer-all.json");
        llvm::raw_fd_ostream readOut(readIR, ec);
        if (ec) return fail("cannot write Print CPU AR MLIR: " + ec.message());
        module->print(readOut); readOut << '\n'; readOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, readAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, readRTL, error)))
          return fail("PrintBridge CPU AR output: " + error);
        llvm::outs() << "Buffered selected Print CPU AR with an independent depth-two native queue in " << readIR << '\n';
      }
      if (mapPrintHostCPUResponseBuffer) {
        if (failed(goldengate::mapPrintBridgeCPUStreamResponseBuffer(circuit, hosts, error)))
          return fail("PrintBridge CPU R buffer: " + error);
        llvm::SmallString<256> readIR(outputDir), readRTL(outputDir), readAnnos(outputDir);
        llvm::sys::path::append(readIR, "post-print-cpu-response-buffer.mlir");
        llvm::sys::path::append(readRTL, "post-print-cpu-response-buffer.sv");
        llvm::sys::path::append(readAnnos, "post-print-cpu-response-buffer-all.json");
        llvm::raw_fd_ostream readOut(readIR, ec);
        if (ec) return fail("cannot write Print CPU R MLIR: " + ec.message());
        module->print(readOut); readOut << '\n'; readOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, readAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, readRTL, error)))
          return fail("PrintBridge CPU R output: " + error);
        llvm::outs() << "Buffered selected Print CPU R with an independent depth-two native queue in " << readIR << '\n';
      }
      if (mapPrintHostCPUWriteResponseBuffer) {
        if (failed(goldengate::mapPrintBridgeCPUStreamWriteResponseBuffer(circuit, hosts, error)))
          return fail("PrintBridge CPU B buffer: " + error);
        llvm::SmallString<256> readIR(outputDir), readRTL(outputDir), readAnnos(outputDir);
        llvm::sys::path::append(readIR, "post-print-cpu-write-response-buffer.mlir");
        llvm::sys::path::append(readRTL, "post-print-cpu-write-response-buffer.sv");
        llvm::sys::path::append(readAnnos, "post-print-cpu-write-response-buffer-all.json");
        llvm::raw_fd_ostream readOut(readIR, ec);
        if (ec) return fail("cannot write Print CPU B MLIR: " + ec.message());
        module->print(readOut); readOut << '\n'; readOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, readAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, readRTL, error)))
          return fail("PrintBridge CPU B output: " + error);
        llvm::outs() << "Buffered selected Print CPU B with an independent depth-two native queue in " << readIR << '\n';
      }
      if (mapPrintHostCPUPort) {
        if (failed(goldengate::mapPrintBridgeCPUStreamPort(circuit, hosts, error)))
          return fail("PrintBridge CPU port: " + error);
        llvm::SmallString<256> readIR(outputDir), readRTL(outputDir), readAnnos(outputDir);
        llvm::sys::path::append(readIR, "post-print-cpu-port.mlir");
        llvm::sys::path::append(readRTL, "post-print-cpu-port.sv");
        llvm::sys::path::append(readAnnos, "post-print-cpu-port-all.json");
        llvm::raw_fd_ostream readOut(readIR, ec);
        if (ec) return fail("cannot write Print CPU port MLIR: " + ec.message());
        module->print(readOut); readOut << '\n'; readOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, readAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, readRTL, error)))
          return fail("PrintBridge CPU port output: " + error);
        llvm::outs() << "Exposed selected Print CPU streams through the native U250 AXI slave in " << readIR << '\n';
      }
      if (mapPrintHostFASEDTokens) {
        if (failed(goldengate::mapPrintBridgeFASEDTokens(circuit, hosts, error)))
          return fail("PrintBridge FASED tokens: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-tokens.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-tokens.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-tokens-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED token MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED token output: " + error);
        llvm::outs() << "Bound eleven selected Print FASED memory channels in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDOutstanding) {
        if (failed(goldengate::mapPrintBridgeFASEDHostOutstanding(circuit, hosts, error)))
          return fail("PrintBridge FASED counters: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-outstanding.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-outstanding.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-outstanding-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED counter MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED counter output: " + error);
        llvm::outs() << "Attached selected Print FASED host-memory counters in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDIngress) {
        if (failed(goldengate::mapPrintBridgeFASEDIngress(circuit, hosts, error)))
          return fail("PrintBridge FASED ingress queues: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-ingress.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-ingress.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-ingress-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED ingress queue MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED ingress queue output: " + error);
        llvm::outs() << "Attached selected Print FASED AW/W/AR ingress queues in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDIngressCredits) {
        if (failed(goldengate::mapPrintBridgeFASEDIngressCredits(circuit, hosts, error)))
          return fail("PrintBridge FASED ingress credits: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-ingress-credits.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-ingress-credits.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-ingress-credits-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED ingress credit MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED ingress credit output: " + error);
        llvm::outs() << "Attached selected Print FASED AW/W ingress credits in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDIngressOrder) {
        if (failed(goldengate::mapPrintBridgeFASEDIngressOrder(circuit, hosts, error)))
          return fail("PrintBridge FASED ingress order: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-ingress-order.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-ingress-order.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-ingress-order-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED ingress order MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED ingress order output: " + error);
        llvm::outs() << "Attached selected Print FASED read/write ingress order in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDIngressIssue) {
        if (failed(goldengate::mapPrintBridgeFASEDIngressIssue(circuit, hosts, error)))
          return fail("PrintBridge FASED ingress issue: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-ingress-issue.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-ingress-issue.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-ingress-issue-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED ingress issue MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED ingress issue output: " + error);
        llvm::outs() << "Attached selected Print FASED strict/relaxed host issue in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDIngressDeadlock) {
        if (failed(goldengate::mapPrintBridgeFASEDIngressDeadlock(circuit, hosts, error)))
          return fail("PrintBridge FASED ingress deadlock: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-ingress-deadlock.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-ingress-deadlock.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-ingress-deadlock-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED ingress deadlock MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED ingress deadlock output: " + error);
        llvm::outs() << "Attached selected Print FASED qualified AW/W enqueue assertions in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDReadBuffer) {
        if (failed(goldengate::mapPrintBridgeFASEDReadBuffer(circuit, hosts, error)))
          return fail("PrintBridge FASED read buffer: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-read-buffer.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-read-buffer.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-read-buffer-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED read buffer MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED read buffer output: " + error);
        llvm::outs() << "Attached selected Print FASED sixteen synchronous 8-beat read response queues in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDReadScheduler) {
        if (failed(goldengate::mapPrintBridgeFASEDReadScheduler(circuit, hosts, error)))
          return fail("PrintBridge FASED read scheduler: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-read-scheduler.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-read-scheduler.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-read-scheduler-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED read scheduler MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED read scheduler output: " + error);
        llvm::outs() << "Attached selected Print FASED read request capture and final-beat retirement in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDWriteEgress) {
        if (failed(goldengate::mapPrintBridgeFASEDWriteEgress(circuit, hosts, error)))
          return fail("PrintBridge FASED write egress: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-write-egress.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-write-egress.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-write-egress-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED write egress MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED write egress output: " + error);
        llvm::outs() << "Attached selected Print FASED write acknowledgment counters and request retirement in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDResponseReleaser) {
        if (failed(goldengate::mapPrintBridgeFASEDResponseReleaser(circuit, hosts, error)))
          return fail("PrintBridge FASED response releaser: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-response-releaser.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-response-releaser.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-response-releaser-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED response releaser MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED response releaser output: " + error);
        llvm::outs() << "Attached selected Print FASED target response occupancy and egress request release in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDTimingCycle) {
        if (failed(goldengate::mapPrintBridgeFASEDTimingCycle(circuit, hosts, error)))
          return fail("PrintBridge FASED timing cycle: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-timing-cycle.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-timing-cycle.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-timing-cycle-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED timing cycle MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED timing cycle output: " + error);
        llvm::outs() << "Attached selected Print FASED enabled cycle counter and latency release deadlines in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDReadLatency) {
        if (failed(goldengate::mapPrintBridgeFASEDReadLatency(circuit, hosts, error)))
          return fail("PrintBridge FASED read latency: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-read-latency.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-read-latency.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-read-latency-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED read latency MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED read latency output: " + error);
        llvm::outs() << "Attached selected Print FASED ten-entry read deadline queue and AR acceptance in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDWriteLatency) {
        if (failed(goldengate::mapPrintBridgeFASEDWriteLatency(circuit, hosts, error)))
          return fail("PrintBridge FASED write latency: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-write-latency.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-write-latency.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-write-latency-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED write latency MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED write latency output: " + error);
        llvm::outs() << "Attached selected Print FASED ten-entry write deadline queue and completion retirement in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDTimingAWQueue) {
        if (failed(goldengate::mapPrintBridgeFASEDTimingAWQueue(circuit, hosts, error)))
          return fail("PrintBridge FASED timing AW queue: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-timing-aw-queue.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-timing-aw-queue.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-timing-aw-queue-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED timing AW queue MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED timing AW queue output: " + error);
        llvm::outs() << "Attached selected Print FASED ten-entry accepted AW ID queue and oldest-ID completion binding in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDWritePairing) {
        if (failed(goldengate::mapPrintBridgeFASEDWritePairing(circuit, hosts, error)))
          return fail("PrintBridge FASED write pairing: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-write-pairing.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-write-pairing.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-write-pairing-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED write pairing MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED write pairing output: " + error);
        llvm::outs() << "Attached selected Print FASED AW/final-W pairing and target-qualified pending counters in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDWriteRetirement) {
        if (failed(goldengate::mapPrintBridgeFASEDWriteRetirement(circuit, hosts, error)))
          return fail("PrintBridge FASED write retirement: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-write-retirement.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-write-retirement.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-write-retirement-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED write retirement MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED write retirement output: " + error);
        llvm::outs() << "Attached selected Print FASED target B ready/valid observation and closed pending write retirement feedback in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDWriteAdmission) {
        if (failed(goldengate::mapPrintBridgeFASEDWriteAdmission(circuit, hosts, error)))
          return fail("PrintBridge FASED write admission: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-write-admission.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-write-admission.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-write-admission-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED write admission MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED write admission output: " + error);
        llvm::outs() << "Attached selected Print FASED pending-full AW/W readiness and preserved AR handshake in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDReadAdmission) {
        if (failed(goldengate::mapPrintBridgeFASEDReadAdmission(circuit, hosts, error)))
          return fail("PrintBridge FASED read admission: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-read-admission.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-read-admission.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-read-admission-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED read admission MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED read admission output: " + error);
        llvm::outs() << "Attached selected Print FASED pending-full AR readiness and accepted final-R retirement in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDRequestLimits) {
        if (failed(goldengate::mapPrintBridgeFASEDRequestLimits(circuit, hosts, error)))
          return fail("PrintBridge FASED request limits: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-request-limits.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-request-limits.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-request-limits-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED request limits MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED request limits output: " + error);
        llvm::outs() << "Attached selected Print FASED host-reset MMIO words 2/3 and four-bit admission maxima in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDLatencyRegisters) {
        if (failed(goldengate::mapPrintBridgeFASEDLatencyRegisters(circuit, hosts, error)))
          return fail("PrintBridge FASED latency registers: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-latency-registers.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-latency-registers.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-latency-registers-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED latency registers MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED latency registers output: " + error);
        llvm::outs() << "Attached selected Print FASED host-reset MMIO words 0/1 and full-width timing latencies in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDFunctionalModelRegister) {
        if (failed(goldengate::mapPrintBridgeFASEDFunctionalModelRegister(circuit, hosts, error)))
          return fail("PrintBridge FASED functional-model register: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-functional-model-register.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-functional-model-register.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-functional-model-register-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED functional-model register MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED functional-model register output: " + error);
        llvm::outs() << "Attached selected Print FASED host-reset MMIO word 18 and bit-zero ingress relaxation in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDResponseErrors) {
        if (failed(goldengate::mapPrintBridgeFASEDResponseErrors(circuit, hosts, error)))
          return fail("PrintBridge FASED response errors: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-response-errors.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-response-errors.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-response-errors-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED response errors MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED response errors output: " + error);
        llvm::outs() << "Attached selected Print FASED host-reset read-only MMIO words 19/20 and accepted host R/B errors in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDStatistics) {
        if (failed(goldengate::mapPrintBridgeFASEDStatistics(circuit, hosts, error)))
          return fail("PrintBridge FASED statistics: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-statistics.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-statistics.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-statistics-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED statistics MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED statistics output: " + error);
        llvm::outs() << "Attached selected Print FASED target-fire read-only MMIO words 14-17 and accepted target AW/AR/W/R counters in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDHistograms) {
        if (failed(goldengate::mapPrintBridgeFASEDHistograms(circuit, hosts, error)))
          return fail("PrintBridge FASED histograms: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-histograms.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-histograms.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-histograms-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED histograms MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED histograms output: " + error);
        llvm::outs() << "Attached selected Print FASED target-fire read-only MMIO words 4-13 and pre-edge read/AW occupancy bins in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDMMIOBank) {
        if (failed(goldengate::mapPrintBridgeFASEDMMIOBank(circuit, hosts, error)))
          return fail("PrintBridge FASED MMIO bank: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-mmio-bank.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-mmio-bank.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-mmio-bank-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED MMIO bank MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED MMIO bank output: " + error);
        llvm::outs() << "Assembled selected Print FASED six MMIO fragments into global words 0-20 with reverse-ready and shared strobes in " << tokenIR << '\n';
      }
      if (mapPrintHostFASEDControl) {
        if (failed(goldengate::mapPrintBridgeFASEDControl(circuit, hosts, error)))
          return fail("PrintBridge FASED control: " + error);
        llvm::SmallString<256> tokenIR(outputDir), tokenRTL(outputDir), tokenAnnos(outputDir);
        llvm::sys::path::append(tokenIR, "post-print-fased-control.mlir");
        llvm::sys::path::append(tokenRTL, "post-print-fased-control.sv");
        llvm::sys::path::append(tokenAnnos, "post-print-fased-control-all.json");
        llvm::raw_fd_ostream tokenOut(tokenIR, ec);
        if (ec) return fail("cannot write Print FASED control MLIR: " + ec.message());
        module->print(tokenOut); tokenOut << '\n'; tokenOut.close();
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnos, error)) ||
            failed(goldengate::emitSimulatorRTL(*module, firPath, tokenRTL, error)))
          return fail("PrintBridge FASED control output: " + error);
        llvm::outs() << "Attached selected Print FASED 21-word MCRFile and exposed local AW/W/B/AR/R control in " << tokenIR << '\n';
      }
      return 0;
    }
    if (failed(mlir::verify(*module)))
      return fail("PrintBridge payload materialization produced invalid FIRRTL IR");
    llvm::SmallString<256> irPath(outputDir), firPath(outputDir), summaryPath(outputDir);
    llvm::sys::path::append(irPath, materializePrintHosts ? "post-print-hosts.mlir" : materializePrintStreams ? "post-print-streams.mlir" : materializePrintAXI ? "post-print-axi.mlir" : materializePrintConfigs ? "post-print-configs.mlir" : materializePrintControls ? "post-print-controls.mlir" :
        materializePrintTokens ? "post-print-tokens.mlir" : "post-print-payloads.mlir");
    llvm::sys::path::append(firPath, "post-print-payloads.fir");
    llvm::sys::path::append(summaryPath, "print-payloads.json");
    std::error_code ec;
    llvm::raw_fd_ostream ir(irPath, ec);
    if (ec) return fail("cannot write print payload IR: " + ec.message());
    module->print(ir); ir << '\n';
    llvm::raw_fd_ostream fir(firPath, ec);
    if (ec) return fail("cannot write print payload FIRRTL: " + ec.message());
    // Export just the combinational boundary. The target may contain CIRCT
    // operations (e.g. multibit_mux) that the FIRRTL text exporter cannot
    // represent; the complete candidate remains in the MLIR artifact above.
    mlir::OwningOpRef<mlir::ModuleOp> payloadIR = mlir::ModuleOp::create(circuit.getLoc());
    mlir::OpBuilder payloadBuilder(&context);
    payloadBuilder.setInsertionPointToStart(payloadIR->getBody());
    auto payloadCircuit = payloadBuilder.create<CircuitOp>(circuit.getLoc(),
        payloadBuilder.getStringAttr(payloads.empty()
            ? "GGPrintBridgePayloads" : payloads.front().getName()));
    payloadBuilder.setInsertionPointToStart(payloadCircuit.getBodyBlock());
    if (payloads.empty())
      payloadBuilder.create<FModuleOp>(circuit.getLoc(),
          payloadBuilder.getStringAttr("GGPrintBridgePayloads"),
          ConventionAttr::get(&context, Convention::Internal), llvm::ArrayRef<PortInfo>{});
    for (auto payload : payloads) payloadBuilder.insert(payload->clone());
    if (failed(mlir::verify(*payloadIR)) ||
        failed(exportFIRFile(*payloadIR, fir, std::nullopt, exportFIRVersion)))
      return fail("cannot export print payload FIRRTL");
    llvm::json::Array summary;
    for (auto payload : payloads) {
      auto layout = payload->getAttrOfType<DictionaryAttr>("goldengate.printPayload");
      llvm::json::Object object{{"module", payload.getName().str()}};
      for (auto field : layout) {
        auto name = field.getName().getValue();
        if (auto value = dyn_cast<StringAttr>(field.getValue()))
          object[name] = value.getValue().str();
        else if (auto value = dyn_cast<IntegerAttr>(field.getValue()))
          object[name] = value.getInt();
      }
      llvm::json::Array records;
      for (auto attr : layout.getAs<ArrayAttr>("records")) {
        auto record = cast<DictionaryAttr>(attr);
        llvm::json::Array widths;
        for (auto width : record.getAs<ArrayAttr>("argumentWidths"))
          widths.push_back(cast<IntegerAttr>(width).getInt());
        records.push_back(llvm::json::Object{
            {"name", record.getAs<StringAttr>("name").getValue().str()},
            {"format", record.getAs<StringAttr>("format").getValue().str()},
            {"offset", record.getAs<IntegerAttr>("offset").getInt()},
            {"width", record.getAs<IntegerAttr>("width").getInt()},
            {"argumentWidths", std::move(widths)}});
      }
      object["records"] = std::move(records);
      summary.push_back(std::move(object));
    }
    llvm::raw_fd_ostream metadata(summaryPath, ec);
    if (ec) return fail("cannot write print payload summary: " + ec.message());
    metadata << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(summary)));
    llvm::outs() << "Materialized " << payloads.size() << " PrintBridge combinational payload modules\n";
    if (materializePrintTokens) {
      llvm::SmallString<256> stagePath(outputDir), stageSummaryPath(outputDir), stageAnnosPath(outputDir);
      llvm::sys::path::append(stagePath, "post-print-tokens.fir");
      llvm::sys::path::append(stageSummaryPath, "print-token-stages.json");
      llvm::sys::path::append(stageAnnosPath, "post-print-tokens-all.json");
      if (failed(goldengate::emitAllAnnotations(circuit, stageAnnosPath, error)))
        return fail("cannot export print token stage annotations: " + error);
      // Keep the standalone stage artifact available for independent comparison.
      if (!stages.empty()) payloadCircuit.setName(stages.front().getName());
      for (auto stage : stages) payloadBuilder.insert(stage->clone());
      llvm::raw_fd_ostream stageFir(stagePath, ec);
      if (ec || failed(mlir::verify(*payloadIR)) ||
          failed(exportFIRFile(*payloadIR, stageFir, std::nullopt, exportFIRVersion)))
        return fail("cannot export print token stage FIRRTL");
      llvm::json::Array stageSummary;
      for (auto stage : stages) {
        auto layout = stage->getAttrOfType<DictionaryAttr>("goldengate.printTokenStage");
        stageSummary.push_back(llvm::json::Object{
            {"module", stage.getName().str()},
            {"payloadModule", layout.getAs<StringAttr>("payloadModule").getValue().str()},
            {"bridgeTarget", layout.getAs<StringAttr>("bridgeTarget").getValue().str()},
            {"resetPortName", layout.getAs<StringAttr>("resetPortName").getValue().str()},
            {"tokenBits", layout.getAs<IntegerAttr>("tokenBits").getInt()},
            {"idleCycleBits", layout.getAs<IntegerAttr>("idleCycleBits").getInt()},
            {"queueDepth", 1}, {"pipe", true}, {"flow", false}});
      }
      llvm::raw_fd_ostream stageMetadata(stageSummaryPath, ec);
      if (ec) return fail("cannot write print token stage summary: " + ec.message());
      stageMetadata << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(stageSummary)));
      llvm::outs() << "Materialized " << stages.size() << " PrintBridge accepted-cycle token stages\n";
      if (materializePrintControls) {
        llvm::SmallString<256> controlPath(outputDir), controlAnnosPath(outputDir), controlSummaryPath(outputDir);
        llvm::sys::path::append(controlPath, "post-print-controls.fir");
        llvm::sys::path::append(controlAnnosPath, "post-print-controls-all.json");
        llvm::sys::path::append(controlSummaryPath, "print-controls.json");
        if (failed(goldengate::emitAllAnnotations(circuit, controlAnnosPath, error)))
          return fail("cannot export print control annotations: " + error);
        if (!controls.empty()) payloadCircuit.setName(controls.front().getName());
        for (auto control : controls) payloadBuilder.insert(control->clone());
        llvm::raw_fd_ostream controlFir(controlPath, ec);
        if (ec || failed(mlir::verify(*payloadIR)) ||
            failed(exportFIRFile(*payloadIR, controlFir, std::nullopt, exportFIRVersion)))
          return fail("cannot export print control FIRRTL");
        llvm::json::Array controlSummary;
        for (auto control : controls) {
          auto layout = control->getAttrOfType<DictionaryAttr>("goldengate.printControl");
          llvm::json::Object entry{{"module", control.getName().str()}};
          for (auto key : {"payloadModule", "tokenStageModule", "bridgeTarget", "resetPortName"})
            entry[key] = layout.getAs<StringAttr>(key).getValue().str();
          for (auto key : {"tokenBits", "idleCycleBits", "cycleBits"})
            entry[key] = layout.getAs<IntegerAttr>(key).getInt();
          entry["roiInclusive"] = layout.getAs<BoolAttr>("roiInclusive").getValue();
          controlSummary.push_back(std::move(entry));
        }
        llvm::raw_fd_ostream controlMetadata(controlSummaryPath, ec);
        if (ec) return fail("cannot write print control summary: " + ec.message());
        controlMetadata << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(controlSummary)));
        llvm::outs() << "Materialized " << controls.size() << " PrintBridge ROI/cycle control wrappers\n";
        if (materializePrintHosts) {
          llvm::SmallString<256> hostPath(outputDir), hostAnnos(outputDir), hostSummaryPath(outputDir);
          llvm::sys::path::append(hostPath, "post-print-hosts.fir");
          llvm::sys::path::append(hostAnnos, "post-print-hosts-all.json");
          llvm::sys::path::append(hostSummaryPath, "print-hosts.json");
          if (failed(goldengate::emitAllAnnotations(circuit, hostAnnos, error)))
            return fail("cannot export print host annotations: " + error);
          llvm::json::Array hostSummary;
          if (!hosts.empty()) payloadCircuit.setName(hosts.front().getName());
          // Only the generated host closure belongs in this standalone artifact.
          llvm::StringSet<> included;
          for (auto m : payloadCircuit.getOps<FModuleLike>()) included.insert(m.getModuleName());
          std::function<void(FModuleOp)> cloneClosure = [&](FModuleOp m) {
            if (!included.insert(m.getName()).second) return;
            m.walk([&](InstanceOp instance) {
              for (auto dependency : circuit.getOps<FModuleOp>())
                if (dependency.getName() == instance.getModuleName()) cloneClosure(dependency);
            });
            payloadBuilder.insert(m->clone());
          };
          for (auto host : hosts) {
            cloneClosure(host);
            auto layout = host->getAttrOfType<DictionaryAttr>("goldengate.printHost");
            llvm::json::Object entry{{"module", host.getName().str()}};
            for (auto key : {"controlModule", "streamModule", "configModule", "mcrModule", "adapterModule", "hostModule", "queueModule", "bridgeTarget", "resetPortName"})
              entry[key] = layout.getAs<StringAttr>(key).getValue().str();
            for (auto key : {"tokenBits", "streamBits", "flushPulseLength", "addressBits", "idBits", "queueDepth", "widthBytes", "countBits"})
              entry[key] = layout.getAs<IntegerAttr>(key).getInt();
            for (auto key : {"synchronousRead", "flow", "pipe"})
              entry[key] = layout.getAs<BoolAttr>(key).getValue();
            hostSummary.push_back(std::move(entry));
          }
          llvm::raw_fd_ostream hostFir(hostPath, ec);
          if (ec || failed(mlir::verify(*payloadIR)) ||
              failed(exportFIRFile(*payloadIR, hostFir, std::nullopt, exportFIRVersion)))
            return fail("cannot export print host FIRRTL");
          llvm::raw_fd_ostream hostMetadata(hostSummaryPath, ec);
          if (ec) return fail("cannot write print host summary: " + ec.message());
          hostMetadata << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(hostSummary)));
          llvm::outs() << "Materialized " << hosts.size() << " PrintBridge local AXI/queued stream hosts\n";
        }
        if (materializePrintStreams) {
          llvm::SmallString<256> streamPath(outputDir), streamAnnosPath(outputDir), streamSummaryPath(outputDir);
          llvm::sys::path::append(streamPath, "post-print-streams.fir");
          llvm::sys::path::append(streamAnnosPath, "post-print-streams-all.json");
          llvm::sys::path::append(streamSummaryPath, "print-streams.json");
          if (failed(goldengate::emitAllAnnotations(circuit, streamAnnosPath, error)))
            return fail("cannot export print stream annotations: " + error);
          llvm::json::Array streamSummary;
          if (!streams.empty()) payloadCircuit.setName(streams.front().getName());
          for (auto wrapper : streams) {
            auto layout = wrapper->getAttrOfType<DictionaryAttr>("goldengate.printStream");
            auto adapterName = layout.getAs<StringAttr>("adapterModule").getValue();
            for (auto m : circuit.getOps<FModuleOp>())
              if (m.getName() == adapterName) payloadBuilder.insert(m->clone());
            payloadBuilder.insert(wrapper->clone());
            llvm::json::Object entry{{"module", wrapper.getName().str()}};
            for (auto key : {"controlModule", "adapterModule", "bridgeTarget", "resetPortName"})
              entry[key] = layout.getAs<StringAttr>(key).getValue().str();
            for (auto key : {"tokenBits", "streamBits", "adapterDepth", "packingRatio"})
              entry[key] = layout.getAs<IntegerAttr>(key).getInt();
            for (auto key : {"lowSliceFirst", "narrowFlushInjection"})
              entry[key] = layout.getAs<BoolAttr>(key).getValue();
            streamSummary.push_back(std::move(entry));
          }
          llvm::raw_fd_ostream streamFir(streamPath, ec);
          if (ec || failed(mlir::verify(*payloadIR)) ||
              failed(exportFIRFile(*payloadIR, streamFir, std::nullopt, exportFIRVersion)))
            return fail("cannot export print stream FIRRTL");
          llvm::raw_fd_ostream streamMetadata(streamSummaryPath, ec);
          if (ec) return fail("cannot write print stream summary: " + ec.message());
          streamMetadata << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(streamSummary)));
          llvm::outs() << "Materialized " << streams.size() << " PrintBridge 512-bit stream boundaries\n";
        }
        if (materializePrintConfigs) {
          llvm::SmallString<256> configPath(outputDir), configAnnosPath(outputDir), configSummaryPath(outputDir);
          llvm::sys::path::append(configPath, "post-print-configs.fir");
          llvm::sys::path::append(configAnnosPath, "post-print-configs-all.json");
          llvm::sys::path::append(configSummaryPath, "print-configs.json");
          if (failed(goldengate::emitAllAnnotations(circuit, configAnnosPath, error)))
            return fail("cannot export print config annotations: " + error);
          if (!configs.empty()) payloadCircuit.setName(configs.front().getName());
          for (auto config : configs) payloadBuilder.insert(config->clone());
          llvm::raw_fd_ostream configFir(configPath, ec);
          if (ec || failed(mlir::verify(*payloadIR)) ||
              failed(exportFIRFile(*payloadIR, configFir, std::nullopt, exportFIRVersion)))
            return fail("cannot export print config FIRRTL");
          llvm::json::Array configSummary;
          for (auto config : configs) {
            auto layout = config->getAttrOfType<DictionaryAttr>("goldengate.printConfig");
            llvm::json::Object entry{{"module", config.getName().str()}};
            for (auto key : {"controlModule", "bridgeTarget", "resetPortName"})
              entry[key] = layout.getAs<StringAttr>(key).getValue().str();
            for (auto key : {"tokenBits", "flushPulseLength"})
              entry[key] = layout.getAs<IntegerAttr>(key).getInt();
            llvm::json::Array registers;
            for (auto attr : layout.getAs<ArrayAttr>("registers")) {
              auto reg = cast<DictionaryAttr>(attr); llvm::json::Object object;
              for (auto key : {"name", "permissions", "reset"})
                object[key] = reg.getAs<StringAttr>(key).getValue().str();
              for (auto key : {"word", "byteOffset", "bits"})
                object[key] = reg.getAs<IntegerAttr>(key).getInt();
              registers.push_back(std::move(object));
            }
            entry["registers"] = std::move(registers);
            configSummary.push_back(std::move(entry));
          }
          llvm::raw_fd_ostream configMetadata(configSummaryPath, ec);
          if (ec) return fail("cannot write print config summary: " + ec.message());
          configMetadata << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(configSummary)));
          llvm::outs() << "Materialized " << configs.size() << " PrintBridge configuration banks\n";
          if (materializePrintAXI) {
            llvm::SmallString<256> axiPath(outputDir), axiAnnosPath(outputDir), axiSummaryPath(outputDir);
            llvm::sys::path::append(axiPath, "post-print-axi.fir");
            llvm::sys::path::append(axiAnnosPath, "post-print-axi-all.json");
            llvm::sys::path::append(axiSummaryPath, "print-axi.json");
            if (failed(goldengate::emitAllAnnotations(circuit, axiAnnosPath, error)))
              return fail("cannot export print AXI annotations: " + error);
            llvm::json::Array axiSummary;
            if (!axi.empty()) payloadCircuit.setName(axi.front().getName());
            for (auto wrapper : axi) {
              auto layout = wrapper->getAttrOfType<DictionaryAttr>("goldengate.printAXI");
              auto adapterName = layout.getAs<StringAttr>("mcrModule").getValue();
              for (auto m : circuit.getOps<FModuleOp>())
                if (m.getName() == adapterName) payloadBuilder.insert(m->clone());
              payloadBuilder.insert(wrapper->clone());
              llvm::json::Object entry{{"module", wrapper.getName().str()}};
              for (auto key : {"configModule", "mcrModule", "bridgeTarget", "resetPortName"})
                entry[key] = layout.getAs<StringAttr>(key).getValue().str();
              for (auto key : {"tokenBits", "flushPulseLength", "addressBits", "idBits"})
                entry[key] = layout.getAs<IntegerAttr>(key).getInt();
              axiSummary.push_back(std::move(entry));
            }
            llvm::raw_fd_ostream axiFir(axiPath, ec);
            if (ec || failed(mlir::verify(*payloadIR)) ||
                failed(exportFIRFile(*payloadIR, axiFir, std::nullopt, exportFIRVersion)))
              return fail("cannot export print AXI FIRRTL");
            llvm::raw_fd_ostream axiMetadata(axiSummaryPath, ec);
            if (ec) return fail("cannot write print AXI summary: " + ec.message());
            axiMetadata << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(axiSummary)));
            llvm::outs() << "Materialized " << axi.size() << " PrintBridge local AXI slaves\n";
          }

        }
      }
    }
    return 0;
  };
  if (materializePrintConstructors) return emitPrintPayloadBoundary();

  if (disableAutoCounter || compileBaseline) {
    std::string error;
    if (compileBaseline) {
      // Scala ConvertExternalToInternalAnnotations gives debug selections the
      // private Golden Gate identity before target lowering and host wrapping.
      if (failed(goldengate::prepareAutoILAAnnotations(circuit, true, {}, error)))
        return fail("AutoILA annotation conversion: " + error);
      // BridgeExtraction precedes the second SFC low-form lowering. Keep this
      // boundary in the normal CIRCT path as well: LowerTypes would otherwise
      // erase the aggregate bridge channel identities needed here.
      if (mlir::failed(goldengate::promoteBridgePorts(circuit, error, true)))
        return fail("BridgeExtraction: " + error);
      if (mlir::failed(mlir::verify(*module)))
        return fail("BridgeExtraction produced invalid FIRRTL IR");
      llvm::SmallString<256> firPath(outputDir), annotationPath(outputDir);
      llvm::sys::path::append(firPath, "post-bridge-extraction.fir");
      llvm::sys::path::append(annotationPath,
                              "post-bridge-extraction-all.json");
      std::error_code writeError;
      llvm::raw_fd_ostream firOut(firPath, writeError);
      if (writeError)
        return fail("cannot write BridgeExtraction FIRRTL: " +
                    writeError.message());
      if (mlir::failed(exportFIRFile(*module, firOut, std::nullopt,
                                    exportFIRVersion)))
        return fail("cannot export BridgeExtraction FIRRTL");
      firOut.close();
      if (mlir::failed(goldengate::emitAllAnnotations(circuit, annotationPath,
                                                      error)))
        return fail("cannot export BridgeExtraction annotations: " + error);
      llvm::outs() << "Promoted CIRCT bridges in " << firPath << '\n';

      // Resolve clock domains while bridge endpoints still have aggregate
      // FIRRTL identities. The SFC computes the same metadata later in its
      // pipeline; retaining it here lets LowerTypes carry it forward.
      if (mlir::failed(goldengate::analyzeChannelClocksAndUpdateBridges(
              circuit, error)))
        return fail("ChannelClockInfo/UpdateBridgeClockInfo: " + error);
      if (mlir::failed(mlir::verify(*module)))
        return fail("bridge clock analysis produced invalid FIRRTL IR");
      llvm::SmallString<256> clockAnnotationPath(outputDir);
      llvm::sys::path::append(clockAnnotationPath,
                              "post-bridge-clocks-all.json");
      if (mlir::failed(goldengate::emitAllAnnotations(
              circuit, clockAnnotationPath, error)))
        return fail("cannot export bridge clock annotations: " + error);
      llvm::outs() << "Resolved CIRCT bridge clocks in "
                   << clockAnnotationPath << '\n';
    }
    if (mlir::failed(goldengate::normalizeFAMEInput(
            *module, circuit, error)))
      return fail("FAME input normalization: " + error);
    if (compileBaseline) {
      // SFC normalizes target resets before FAME introduces gated clocks.
      goldengate::coerceAsyncToSyncReset(circuit);
      llvm::outs() << "Coerced CIRCT target resets to synchronous Bool resets\n";
      // Aggregate external ports acquire their final scalar signature at this
      // boundary. Match retained inline RTL as well as source-path resources.
      if (blackboxContracts.empty() &&
          failed(goldengate::installKnownExternalDependencyContracts(circuit, error)))
        return fail("lowered known external module dependencies: " + error);
    }
    if (compileBaseline && enableSynthAsserts) {
      mlir::PassManager lowForm(module->getContext());
      lowForm.nest<CircuitOp>().addNestedPass<FModuleOp>(createExpandWhensPass());
      if (failed(lowForm.run(*module)))
        return fail("enabled AssertionSynthesis ExpandWhens failed");
      unsigned assertions = 0;
      if (failed(goldengate::synthesizeAssertions(circuit, assertions, error)))
        return fail("enabled AssertionSynthesis: " + error);
      llvm::outs() << "Synthesized " << assertions
                   << " target assertion instances for CIRCT host binding\n";
    }
    unsigned removed = 0;
    if (enableAutoCounterPrintf || enableAutoCounterCSV) {
      mlir::PassManager lowForm(module->getContext());
      lowForm.nest<CircuitOp>().addNestedPass<FModuleOp>(createExpandWhensPass());
      if (failed(lowForm.run(*module)))
        return fail("enabled AutoCounter ExpandWhens failed");
      // User-supplied cover-module selection remains a later compiler option;
      // explicitly annotated events follow the SFC printf implementation now.
      auto synthesis = enableAutoCounterCSV
          ? goldengate::synthesizeEnabledAutoCounterCSV(circuit, {}, removed, error)
          : goldengate::synthesizeEnabledAutoCounterPrintf(circuit, {}, removed, error);
      if (failed(synthesis)) return fail("enabled AutoCounter synthesis: " + error);
    } else if (mlir::failed(goldengate::dropDisabledAutoCounterAnnotations(
                   circuit, removed, error))) {
      return fail("AutoCounter cleanup: " + error);
    }
    if (mlir::failed(mlir::verify(*module)))
      return fail("AutoCounter pipeline produced invalid FIRRTL IR");
    llvm::SmallString<256> irPath(outputDir), annotationPath(outputDir);
    llvm::sys::path::append(irPath, "post-autocounter.mlir");
    llvm::sys::path::append(annotationPath, "post-autocounter-all.json");
    std::error_code writeError = emitDebugSnapshot(
        module->getOperation(), irPath, emitDebugSnapshots);
    if (writeError)
      return fail("cannot write post-AutoCounter MLIR: " +
                  writeError.message());
    if (mlir::failed(goldengate::emitAllAnnotations(circuit, annotationPath,
                                                    error)))
      return fail("cannot export post-AutoCounter annotations: " + error);
    llvm::outs() << ((enableAutoCounterPrintf || enableAutoCounterCSV) ? "Synthesized " : "Dropped ") << removed
                 << ((enableAutoCounterPrintf || enableAutoCounterCSV) ? " enabled AutoCounter domains/events in " :
                                               " disabled AutoCounter annotations in ")
                 << annotationPath << "; lowered FIRRTL in " << irPath << '\n';
    if (compileBaseline) {
      // The default FireSim configuration has SynthPrints=false. Scala still
      // consumes its selections before TriggerWiring, preserving printf RTL.
      // Enabled prints follow the Scala pass order through target FAME. The
      // explicit stop leaves local host interfaces for later platform mapping.
      unsigned removedPrintSelections = 0;
      if (enableSynthPrints) {
        mlir::PassManager lowForm(module->getContext());
        lowForm.nest<CircuitOp>().addNestedPass<FModuleOp>(createExpandWhensPass());
        if (failed(lowForm.run(*module)))
          return fail("enabled PrintSynthesis ExpandWhens failed");
        llvm::SmallVector<goldengate::PrintStub> stubs;
        llvm::SmallVector<goldengate::WiredPrint> routes;
        if (failed(goldengate::synthesizePrintStubs(circuit, stubs, error)) ||
            failed(goldengate::wirePrintStubsToTop(circuit, stubs, routes, error)) ||
            failed(goldengate::completePrintClockWiring(circuit, stubs, routes, error)) ||
            failed(goldengate::completePrintSynthesis(circuit, stubs, error)))
          return fail("enabled PrintSynthesis: " + error);
        if (failed(mlir::verify(*module)))
          return fail("enabled PrintSynthesis produced invalid FIRRTL IR");
        llvm::outs() << "Synthesized " << routes.size()
                     << " printf instances for CIRCT FAME host binding\n";
      } else if (failed(goldengate::dropDisabledPrintAnnotations(
                     circuit, removedPrintSelections, error))) {
        return fail("disabled PrintSynthesis: " + error);
      }
      llvm::SmallString<256> debugIRPath(outputDir), debugAnnotationPath(outputDir);
      llvm::sys::path::append(debugIRPath, "post-debug-synthesis.mlir");
      llvm::sys::path::append(debugAnnotationPath, "post-debug-synthesis-all.json");
      std::error_code debugEC = emitDebugSnapshot(
          module->getOperation(), debugIRPath, emitDebugSnapshots);
      if (debugEC) return fail("cannot write debug synthesis MLIR: " + debugEC.message());
      if (failed(goldengate::emitAllAnnotations(circuit, debugAnnotationPath, error)))
        return fail("cannot export debug synthesis annotations: " + error);
      if (!enableSynthPrints)
        llvm::outs() << "Consumed " << removedPrintSelections
                     << " disabled SynthPrintf selections in "
                     << debugAnnotationPath << '\n';

      unsigned consumedTriggerSources = 0;
      if (mlir::failed(goldengate::wireTriggers(
              circuit, consumedTriggerSources, error)))
        return fail("TriggerWiring: " + error);
      llvm::SmallString<256> triggerIRPath(outputDir);
      llvm::sys::path::append(triggerIRPath, "post-trigger-wiring.mlir");
      std::error_code triggerEC = emitDebugSnapshot(
          module->getOperation(), triggerIRPath, emitDebugSnapshots, false);
      if (triggerEC) return fail("cannot write post-trigger wiring IR: " + triggerEC.message());
      llvm::SmallString<256> triggerAllAnnotationPath(outputDir);
      llvm::sys::path::append(triggerAllAnnotationPath, "post-trigger-wiring-all.json");
      if (mlir::failed(goldengate::emitAllAnnotations(
              circuit, triggerAllAnnotationPath, error)))
        return fail("cannot export all trigger wiring annotations: " + error);
      llvm::SmallString<256> triggerAnnotationPath(outputDir);
      llvm::sys::path::append(triggerAnnotationPath,
                              "post-trigger-wiring.json");
      if (mlir::failed(goldengate::emitFAMEAnnotations(
              circuit, triggerAnnotationPath, error)))
        return fail("cannot export trigger wiring annotations: " + error);
      llvm::outs() << "Consumed " << consumedTriggerSources
                   << " CIRCT trigger source annotations in "
                   << triggerAnnotationPath << '\n';

      // MidasTransforms wires global reset after TriggerWiring and before
      // WrapTop. Even with no debug sinks the pass consumes the source; its
      // target must not survive with the pre-wrapper circuit identity.
      {
        unsigned wiredResetSinks = 0;
        if (failed(goldengate::wireGlobalReset(circuit, wiredResetSinks, error)))
          return fail("GlobalResetConditionWiring: " + error);
        if (failed(mlir::verify(*module)))
          return fail("GlobalResetConditionWiring produced invalid FIRRTL IR");
        llvm::SmallString<256> resetIRPath(outputDir), resetAnnotationPath(outputDir);
        llvm::sys::path::append(resetIRPath, "post-global-reset-wiring.mlir");
        llvm::sys::path::append(resetAnnotationPath, "post-global-reset-wiring-all.json");
        std::error_code resetEC = emitDebugSnapshot(
            module->getOperation(), resetIRPath, emitDebugSnapshots, false);
        if (resetEC) return fail("cannot write global reset wiring IR: " + resetEC.message());
        if (failed(goldengate::emitAllAnnotations(circuit, resetAnnotationPath, error)))
          return fail("cannot export global reset wiring annotations: " + error);
        llvm::outs() << "Wired " << wiredResetSinks << " CIRCT global reset sinks in "
                     << resetIRPath << '\n';
      }

      // Synthesized instrumentation bridges were absent from the initial clock map.
      // Refresh their metadata after reset wiring, as in MidasTransforms.
      if ((enableSynthPrints || enableAutoCounterCSV || enableSynthAsserts) &&
          failed(goldengate::analyzeChannelClocksAndUpdateBridges(circuit, error)))
        return fail("enabled instrumentation bridge clock analysis: " + error);
      if (mlir::failed(goldengate::wrapTop(circuit, error)))
        return fail("WrapTop: " + error);
      if (enableAutoILA && failed(goldengate::prepareAutoILAAnnotations(
              circuit, false, originalTargetName, error)))
        return fail("WrapTop debug circuit identity: " + error);
      const std::string fameDebugCircuit = circuit.getName().str();
      // The base Golden Gate configuration leaves model multithreading off.
      // Scala still runs this pass, consuming candidate threading annotations
      // before its post-wrap boundary.
      if (mlir::failed(goldengate::labelMultiThreadedInstances(
              circuit, enableMultiThreading, error)))
        return fail("LabelMultiThreadedInstances: " + error);
      if (mlir::failed(mlir::verify(*module)))
        return fail("WrapTop produced invalid FIRRTL IR");
      llvm::SmallString<256> wrapIRPath(outputDir), wrapAnnotationPath(outputDir);
      llvm::sys::path::append(wrapIRPath, "post-wrap-top.mlir");
      llvm::sys::path::append(wrapAnnotationPath, "post-wrap-top-all.json");
      std::error_code wrapWriteError = emitDebugSnapshot(
          module->getOperation(), wrapIRPath, emitDebugSnapshots);
      if (wrapWriteError)
        return fail("cannot write wrapped MLIR: " +
                    wrapWriteError.message());
      if (mlir::failed(goldengate::emitAllAnnotations(
              circuit, wrapAnnotationPath, error)))
        return fail("cannot export wrapped annotations: " + error);
      llvm::outs() << "Wrapped CIRCT top in " << wrapIRPath << '\n';

      // MidasTransforms gates LabelSRAMModels on GenerateMultiCycleRamModels,
      // whose default is false. Memory annotations select the memories, while
      // WithMultiCycleRamModels/MCRams or the explicit native flag enable the
      // transform. Disabled builds retain selections and inline memory behavior.
      unsigned selectedSRAMs = 0;
      if (enableMultiCycleRamModels &&
          failed(goldengate::labelSRAMModels(circuit, selectedSRAMs, error)))
        return fail("LabelSRAMModels: " + error);
      unsigned promotedModels = 0;
      if (mlir::failed(goldengate::extractModels(circuit, promotedModels,
                                               error)))
        return fail("ExtractModel: " + error);
      if (mlir::failed(mlir::verify(*module)))
        return fail("ExtractModel produced invalid FIRRTL IR");
      llvm::SmallString<256> modelIRPath(outputDir), modelAnnotationPath(outputDir);
      llvm::sys::path::append(modelIRPath, "post-extract-model.mlir");
      llvm::sys::path::append(modelAnnotationPath,
                              "post-extract-model-all.json");
      std::error_code modelWriteError = emitDebugSnapshot(
          module->getOperation(), modelIRPath, emitDebugSnapshots);
      if (modelWriteError)
        return fail("cannot write extracted-model MLIR: " +
                    modelWriteError.message());
      if (mlir::failed(goldengate::emitAllAnnotations(
              circuit, modelAnnotationPath, error)))
        return fail("cannot export extracted-model annotations: " + error);
      llvm::outs() << "Promoted " << promotedModels << " CIRCT models in "
                   << modelIRPath << '\n';

      // SRAM labeling and PrintSynthesis introduce aggregate ports after the
      // first lowering. Match Scala's post-ExtractModel lowering so each
      // leaf has a direct model/top connection for InferModelPorts.
      if ((enableSynthPrints || enableAutoCounterCSV || enableMultiThreading || selectedSRAMs) &&
          failed(goldengate::lowerTypesWithRetainedTargets(*module, circuit, error)))
        return fail("post-ExtractModel LowerTypes: " + error);

      // SFC deduplicates promoted target definitions before FAME scheduling.
      // Repeated elaborated tiles may have distinct definition names despite
      // identical hardware; grouping must see their canonical shared identity.
      if (enableMultiThreading) {
        unsigned removed = 0;
        if (failed(goldengate::deduplicateModels(circuit, removed, error)))
          return fail("threaded model deduplication: " + error);
        llvm::SmallString<256> dedupIR(outputDir), dedupAnnotations(outputDir);
        llvm::sys::path::append(dedupIR, "post-model-dedup.mlir");
        llvm::sys::path::append(dedupAnnotations, "post-model-dedup-all.json");
        auto ec = emitDebugSnapshot(module->getOperation(), dedupIR, emitDebugSnapshots);
        if (ec) return fail("cannot write model deduplication MLIR: " + ec.message());
        if (failed(goldengate::emitAllAnnotations(circuit, dedupAnnotations, error)))
          return fail("cannot write model deduplication annotations: " + error);
        llvm::outs() << "Deduplicated " << removed << " native target definitions\n";
      }

      if (mlir::failed(mlir::verify(*module)))
        return fail("invalid FIRRTL IR before PromotePassthroughConnections");
      unsigned promotedConnections = 0;
      if (mlir::failed(goldengate::promotePassthroughConnections(
              circuit, promotedConnections, error)))
        return fail("PromotePassthroughConnections: " + error);
      if (mlir::failed(mlir::verify(*module)))
        return fail("PromotePassthroughConnections produced invalid FIRRTL IR");
      llvm::SmallString<256> passthroughIRPath(outputDir);
      llvm::SmallString<256> passthroughAnnotationPath(outputDir);
      llvm::sys::path::append(passthroughIRPath,
                              "post-promote-passthrough.mlir");
      llvm::sys::path::append(passthroughAnnotationPath,
                              "post-promote-passthrough.json");
      std::error_code passthroughWriteError = emitDebugSnapshot(
          module->getOperation(), passthroughIRPath, emitDebugSnapshots);
      if (passthroughWriteError)
        return fail("cannot write promoted passthrough MLIR: " +
                    passthroughWriteError.message());
      if (mlir::failed(goldengate::emitFAMEAnnotations(
              circuit, passthroughAnnotationPath, error)))
        return fail("cannot export passthrough annotations: " + error);
      llvm::outs() << "Promoted " << promotedConnections
                   << " CIRCT passthrough connections in "
                   << passthroughIRPath << '\n';

      if (mlir::failed(goldengate::addFAMEDefaults(circuit, error)))
        return fail("FAMEDefaults: " + error);
      if (mlir::failed(mlir::verify(*module)))
        return fail("FAMEDefaults produced invalid FIRRTL IR");
      llvm::SmallString<256> defaultsIRPath(outputDir);
      llvm::SmallString<256> defaultsAnnotationPath(outputDir);
      llvm::sys::path::append(defaultsIRPath, "post-fame-defaults.mlir");
      llvm::sys::path::append(defaultsAnnotationPath,
                              "post-fame-defaults.json");
      std::error_code defaultsWriteError = emitDebugSnapshot(
          module->getOperation(), defaultsIRPath, emitDebugSnapshots);
      if (defaultsWriteError)
        return fail("cannot write FAMEDefaults MLIR: " +
                    defaultsWriteError.message());
      if (mlir::failed(goldengate::emitFAMEAnnotations(
              circuit, defaultsAnnotationPath, error)))
        return fail("cannot export FAMEDefaults annotations: " + error);
      llvm::outs() << "Applied CIRCT FAMEDefaults in "
                   << defaultsIRPath << '\n';

      if (mlir::failed(goldengate::findDefaultClocks(circuit, error)))
        return fail("FindDefaultClocks: " + error);
      if (mlir::failed(mlir::verify(*module)))
        return fail("FindDefaultClocks produced invalid FIRRTL IR");
      llvm::SmallString<256> inferredClockAnnotationPath(outputDir);
      llvm::sys::path::append(inferredClockAnnotationPath,
                              "post-find-default-clocks.json");
      if (mlir::failed(goldengate::emitFAMEAnnotations(
              circuit, inferredClockAnnotationPath, error)))
        return fail("cannot export inferred clock annotations: " + error);
      llvm::outs() << "Inferred CIRCT model channel clocks in "
                   << inferredClockAnnotationPath << '\n';

      if (mlir::failed(goldengate::exciseChannels(circuit, error)))
        return fail("ChannelExcision: " + error);
      if (mlir::failed(mlir::verify(*module)))
        return fail("ChannelExcision produced invalid FIRRTL IR");
      llvm::SmallString<256> excisionIRPath(outputDir);
      llvm::SmallString<256> excisionAnnotationPath(outputDir);
      llvm::sys::path::append(excisionIRPath, "post-channel-excision.mlir");
      llvm::sys::path::append(excisionAnnotationPath,
                              "post-channel-excision.json");
      std::error_code excisionWriteError = emitDebugSnapshot(
          module->getOperation(), excisionIRPath, emitDebugSnapshots);
      if (excisionWriteError)
        return fail("cannot write ChannelExcision MLIR: " +
                    excisionWriteError.message());
      if (mlir::failed(goldengate::emitFAMEAnnotations(
              circuit, excisionAnnotationPath, error)))
        return fail("cannot export ChannelExcision annotations: " + error);
      llvm::outs() << "Excised CIRCT channels in " << excisionIRPath << '\n';

      if (mlir::failed(goldengate::inferModelPorts(circuit, error)))
        return fail("InferModelPorts: " + error);
      if (mlir::failed(mlir::verify(*module)))
        return fail("InferModelPorts produced invalid FIRRTL IR");
      llvm::SmallString<256> inferredPortsIRPath(outputDir);
      llvm::SmallString<256> inferredPortsAnnotationPath(outputDir);
      llvm::sys::path::append(inferredPortsIRPath,
                              "post-infer-model-ports.mlir");
      llvm::sys::path::append(inferredPortsAnnotationPath,
                              "post-infer-model-ports.json");
      std::error_code inferredPortsWriteError = emitDebugSnapshot(
          module->getOperation(), inferredPortsIRPath, emitDebugSnapshots);
      if (inferredPortsWriteError)
        return fail("cannot write InferModelPorts MLIR: " +
                    inferredPortsWriteError.message());
      if (mlir::failed(goldengate::emitFAMEAnnotations(
              circuit, inferredPortsAnnotationPath, error)))
        return fail("cannot export InferModelPorts annotations: " + error);
      llvm::outs() << "Inferred CIRCT model ports in "
                   << inferredPortsIRPath << '\n';

      llvm::SmallPtrSet<Operation *, 4> selectedGraphDefinitions;
      for (auto attr : circuit->getAttrOfType<ArrayAttr>("rawAnnotations")) {
        Annotation annotation(attr);
        if (!annotation.isClass(goldengate::AnnotationClasses::FAMETransform)) continue;
        auto target = annotation.getMember<StringAttr>("target");
        if (!target) return fail("FAME graph selection needs a model target");
        auto resolved = goldengate::resolveAnnotationTarget(circuit, target.getValue(), error);
        if (!resolved || resolved->port) return fail("invalid FAME graph selection: " + error);
        selectedGraphDefinitions.insert(resolved->module.getOperation());
      }
      if (selectedSRAMs || selectedGraphDefinitions.size() > 1 || enableMultiThreading) {
        if (selectedSRAMs) {
          mlir::PassManager normalized(module->getContext());
          normalized.nest<CircuitOp>().addNestedPass<FModuleOp>(createExpandWhensPass());
          if (failed(normalized.run(*module)))
            return fail("selected SRAM last-connect normalization failed");
        }
        goldengate::FAMEModelGraphResult graph;
        if (failed(goldengate::rewriteFAMEModelGraph(circuit, graph, error,
                                                     !stopAfterPrintHostBinding,
                                                     enableMultiThreading,
                                                     goldengate::FAME5ClockSemantics::XilinxBUFGCE)))
          return fail("generalized FAME model graph: " + error);
        // Selected memories participate in the same topology-driven FAME graph
        // as all other models. Replace only their typed, channelized wrappers
        // after the shared clock and transport construction has completed.
        if (selectedSRAMs) {
          unsigned materialized = 0;
          if (failed(goldengate::materializeSelectedRAMModels(circuit, materialized, error)))
            return fail("selected SRAM simulator hardware: " + error);
          if (materialized != selectedSRAMs)
            return fail("selected SRAM definitions were not all materialized");
          llvm::outs() << "Materialized " << materialized
                       << " selected native SRAM definitions for FireSim host assembly\n";
        }
        if (failed(verify(*module))) return fail("FAME model graph produced invalid IR");
        llvm::SmallString<256> graphIR(outputDir), graphAnnotations(outputDir);
        llvm::sys::path::append(graphIR, "post-fame-model-graph.mlir");
        llvm::sys::path::append(graphAnnotations, "post-fame-model-graph-all.json");
        auto graphEC = emitDebugSnapshot(module->getOperation(), graphIR, emitDebugSnapshots);
        if (graphEC) return fail("cannot write FAME model graph: " + graphEC.message());
        if (failed(goldengate::emitAllAnnotations(circuit, graphAnnotations, error)))
          return fail("cannot write FAME model graph annotations: " + error);
        // Keep physical sharing and its startup/reset obligations in normal
        // compiler products; diagnostic MLIR snapshots are optional.
        OpBuilder graphBuilder(circuit.getContext());
        auto groups = circuit->getAttrOfType<ArrayAttr>("goldengate.fame5.groups");
        llvm::SmallString<256> graphMetadata(outputDir);
        llvm::sys::path::append(graphMetadata, "fame-model-graph.json");
        auto metadata = graphBuilder.getDictionaryAttr({
            graphBuilder.getNamedAttr("schema_version", graphBuilder.getI32IntegerAttr(1)),
            graphBuilder.getNamedAttr("definitions", graphBuilder.getI32IntegerAttr(graph.definitions)),
            graphBuilder.getNamedAttr("instances", graphBuilder.getI32IntegerAttr(graph.instances)),
            graphBuilder.getNamedAttr("clock_domains", graphBuilder.getI32IntegerAttr(graph.clockDomains)),
            graphBuilder.getNamedAttr("data_endpoints", graphBuilder.getI32IntegerAttr(graph.dataEndpoints)),
            graphBuilder.getNamedAttr("threading_requested", graphBuilder.getBoolAttr(enableMultiThreading)),
            graphBuilder.getNamedAttr("threaded_groups", graphBuilder.getI32IntegerAttr(graph.threadedGroups)),
            graphBuilder.getNamedAttr("shared_threads", graphBuilder.getI32IntegerAttr(graph.sharedThreads)),
            graphBuilder.getNamedAttr("groups", groups ? groups : graphBuilder.getArrayAttr({}))});
        if (failed(goldengate::emitJSONAttribute(metadata, graphMetadata, error)))
          return fail("cannot write FAME model graph metadata: " + error);
        llvm::outs() << "Composed " << graph.definitions << " FAME definitions, "
                     << graph.instances << " instances and " << graph.clockDomains << " domains\n";
        if (stopAfterPrintHostBinding) return emitPrintPayloadBoundary();
      } else {
      // Snapshot annotation-selected inputs, outputs and data dependencies
      // before channelization changes port identities. This baseline path
      // currently supports one model/clock hub.
      llvm::SmallVector<goldengate::FAMEOutputSelection> selectedOutputs;
      llvm::SmallVector<goldengate::FAMEInputSelection> selectedInputs;
      FModuleOp selectedOutputModel;
      for (auto attr : circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations")) {
        Annotation annotation(attr);
        if (!annotation.isClass(goldengate::AnnotationClasses::FAMETransform))
          continue;
        auto target = annotation.getMember<mlir::StringAttr>("target");
        if (!target)
          return fail("FAME output selection needs a model target");
        auto resolved = goldengate::resolveAnnotationTarget(
            circuit, target.getValue(), error);
        auto model = resolved && !resolved->port
                         ? dyn_cast<FModuleOp>(resolved->module.getOperation())
                         : FModuleOp{};
        if (!model)
          return fail("FAME output selection has an invalid model target: " + error);
        if (selectedOutputModel && selectedOutputModel != model)
          return fail("baseline FAME output selection needs one model");
        selectedOutputModel = model;
      }
      if (!selectedOutputModel)
        return fail("FAME output selection has no transformed model");
      auto dataSelection = goldengate::analyzeFAMEDataSelection(
          circuit, selectedOutputModel, error);
      if (!dataSelection)
        return fail("FAME data selection: " + error);
      selectedInputs = std::move(dataSelection->inputs);
      selectedOutputs = std::move(dataSelection->outputs);
      llvm::json::Array outputInventory;
      for (const auto &output : selectedOutputs) {
        llvm::json::Array dependencies;
        for (const auto &input : output.dependency.inputChannels)
          dependencies.push_back(input);
        llvm::json::Array aliases;
        for (const auto &alias : output.globalAliases)
          aliases.push_back(alias.name);
        outputInventory.push_back(llvm::json::Object{
            {"globalName", output.globalName}, {"localName", output.localName},
            {"globalAliases", std::move(aliases)},
            {"fieldCount", output.fieldCount},
            {"inputChannels", std::move(dependencies)}});
      }
      llvm::SmallString<256> outputSelectionPath(outputDir);
      llvm::sys::path::append(outputSelectionPath, "fame-output-selection.json");
      std::error_code selectionWriteError;
      llvm::raw_fd_ostream selectionOut(outputSelectionPath, selectionWriteError);
      if (selectionWriteError)
        return fail("cannot write FAME output selection: " +
                    selectionWriteError.message());
      selectionOut << llvm::formatv("{0:2}\n", llvm::json::Value(
          llvm::json::Object{{"model", selectedOutputModel.getName().str()},
                             {"outputs", std::move(outputInventory)}}));
      selectionOut.close();
      llvm::json::Array inputInventory;
      for (const auto &input : selectedInputs)
        inputInventory.push_back(llvm::json::Object{
            {"globalName", input.globalName}, {"localName", input.localName},
            {"fieldCount", input.fieldCount}});
      llvm::SmallString<256> inputSelectionPath(outputDir);
      llvm::sys::path::append(inputSelectionPath, "fame-input-selection.json");
      llvm::raw_fd_ostream inputSelectionOut(inputSelectionPath, selectionWriteError);
      if (selectionWriteError)
        return fail("cannot write FAME input selection: " +
                    selectionWriteError.message());
      inputSelectionOut << llvm::formatv("{0:2}\n", llvm::json::Value(
          llvm::json::Object{{"model", selectedOutputModel.getName().str()},
                             {"inputs", std::move(inputInventory)}}));
      inputSelectionOut.close();

      auto currentAnnotations =
          circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations");
      if (!currentAnnotations)
        return fail("FAME host control needs retained annotations");
      std::set<mlir::Operation *> preparedModels;
      for (auto attr : currentAnnotations) {
        Annotation annotation(attr);
        if (!annotation.isClass(goldengate::AnnotationClasses::FAMETransform))
          continue;
        auto target = annotation.getMember<mlir::StringAttr>("target");
        if (!target)
          return fail("FAME transform annotation has no module target");
        std::string targetError;
        auto resolved = goldengate::resolveAnnotationTarget(
            circuit, target.getValue(), targetError);
        if (!resolved || resolved->port)
          return fail("invalid FAME model target: " + targetError);
        auto model = mlir::dyn_cast<FModuleOp>(resolved->module.getOperation());
        if (!model)
          return fail("FAME model target is not an internal module");
        if (!preparedModels.insert(model.getOperation()).second)
          continue;
        // Match the generalized model-graph path and SFC FAMETransform:
        // protections rooted in a transformed model are consumed before its
        // scalar ports become token channels. Untransformed descendants keep
        // their original protections for the simulator RTL backend.
        if (mlir::failed(goldengate::consumeFAMEModelDontTouches(
                circuit, {model}, targetError)))
          return fail("FAME model DontTouch consumption: " + targetError);
        if (mlir::failed(goldengate::addFAMEHostControl(circuit, model,
                                                        targetError)))
          return fail("FAME host control: " + targetError);
      }
      currentAnnotations =
          circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations");
      if (mlir::failed(mlir::verify(*module)))
        return fail("FAME host control produced invalid FIRRTL IR");
      llvm::SmallString<256> hostControlIRPath(outputDir);
      llvm::sys::path::append(hostControlIRPath, "post-fame-host-control.mlir");
      std::error_code hostControlWriteError = emitDebugSnapshot(
          module->getOperation(), hostControlIRPath, emitDebugSnapshots);
      if (hostControlWriteError)
        return fail("cannot write FAME host-control MLIR: " +
                    hostControlWriteError.message());
      llvm::outs() << "Added CIRCT FAME host controls in "
                   << hostControlIRPath << '\n';

      // The clock channel is the first FAME input channel. Resolve it from
      // retained targets after InferModelPorts and replace the scalar clock
      // port with the decoupled channel on both the wrapper and model.
      auto clockHierarchy = goldengate::analyzeTopHierarchy(circuit, error);
      if (!clockHierarchy)
        return fail("FAME clock hierarchy: " + error);
      std::optional<goldengate::GGChannelConnection> clockChannel;
      std::optional<goldengate::ModelPortGroup> clockGroup;
      for (auto attr : currentAnnotations) {
        Annotation annotation(attr);
        if (annotation.isClass(goldengate::AnnotationClasses::ChannelConnection)) {
          auto candidate = goldengate::analyzeChannelConnection(circuit, annotation,
                                                                error);
          if (!candidate)
            return fail("FAME clock channel: " + error);
          if (candidate->kind == goldengate::ChannelKind::TargetClock) {
            if (clockChannel)
              return fail("multiple target clock channels");
            clockChannel = std::move(*candidate);
          }
        } else if (annotation.isClass(goldengate::AnnotationClasses::ChannelPorts)) {
          auto candidate = goldengate::analyzeModelPortGroup(circuit, annotation,
                                                              error);
          if (!candidate)
            return fail("FAME clock model ports: " + error);
          if (!candidate->clockPort &&
              llvm::all_of(candidate->ports, [&](unsigned port) {
                return isa<ClockType>(candidate->module.getPorts()[port].type);
              })) {
            if (clockGroup)
              return fail("multiple target clock model groups");
            clockGroup = std::move(*candidate);
          }
        }
      }
      if (!clockChannel || !clockGroup)
        return fail("FAME target clock channel or model group is missing");
      llvm::SmallVector<goldengate::ModelPortGroup> clockGroups;
      clockGroups.push_back(*clockGroup);
      auto clockBindings = goldengate::bindChannelToModels(
          *clockChannel, *clockHierarchy, clockGroups, error);
      if (!clockBindings || clockBindings->size() != 1)
        return fail("FAME clock model binding: " + error);
      if (clockGroup->module.getOperation() != selectedOutputModel.getOperation())
        return fail("baseline FAME output model differs from clock hub");
      auto clockDomains = goldengate::analyzeFAMEHubClockDomains(
          *clockChannel, *clockHierarchy, clockBindings->front(), error);
      if (!clockDomains)
        return fail(error);
      auto channelClockDomains = goldengate::analyzeFAMEChannelClockDomains(
          circuit, selectedOutputModel, *clockDomains, error);
      if (!channelClockDomains)
        return fail("FAME channel clock domains: " + error);
      auto channelClockName = [&](llvm::StringRef global, llvm::StringRef local,
                                  Direction direction) -> std::optional<std::string> {
        for (const auto &assignment : *channelClockDomains)
          if (assignment.globalName == global && assignment.localName == local &&
              assignment.direction == direction)
            return assignment.modelClockName;
        return std::nullopt;
      };
      llvm::SmallVector<FModuleLike> clockModels;
      clockModels.push_back(clockGroup->module);
      llvm::SmallVector<goldengate::GGChannelConnection, 0> clockChannels;
      clockChannels.push_back(*clockChannel);
      auto clockPlan = goldengate::analyzeFAMEPorts(
          *clockHierarchy, *clockBindings, clockChannels, clockModels, error);
      if (!clockPlan || clockPlan->sinks.size() != 1)
        return fail("FAME clock port plan: " + error);
      if (failed(goldengate::rewriteFAMEHubClockChannel(
              *clockHierarchy, clockPlan->sinks.front(), *clockDomains,
              enableAutoILA, error)))
        return fail("FAME clock input channel: " + error);
      auto renameClock = [&](Annotation &annotation, llvm::StringRef member,
                             llvm::StringRef from, llvm::StringRef to) {
        auto entries = annotation.getMember<mlir::ArrayAttr>(member);
        if (!entries)
          return 0u;
        unsigned count = 0;
        llvm::SmallVector<mlir::Attribute> replaced;
        for (auto entry : entries) {
          auto value = dyn_cast<mlir::StringAttr>(entry);
          if (value && value.getValue() == from) {
            replaced.push_back(mlir::StringAttr::get(&context, to));
            ++count;
          } else {
            replaced.push_back(entry);
          }
        }
        if (count)
          annotation.setMember(member, mlir::ArrayAttr::get(&context, replaced));
        return count;
      };
      std::string prefix = "~" + circuit.getName().str() + "|";
      if (failed(mlir::verify(*module)))
        return fail("FAME clock channel produced invalid FIRRTL IR");
      llvm::SmallString<256> clockIRPath(outputDir);
      llvm::SmallString<256> clockAnnotationPath(outputDir);
      llvm::sys::path::append(clockIRPath, "post-fame-clock-channel.mlir");
      llvm::sys::path::append(clockAnnotationPath,
                              "post-fame-clock-channel.json");
      std::error_code clockWriteError = emitDebugSnapshot(
          module->getOperation(), clockIRPath, emitDebugSnapshots);
      if (clockWriteError)
        return fail("cannot write FAME clock-channel MLIR: " +
                    clockWriteError.message());
      if (failed(goldengate::emitFAMEAnnotations(
              circuit, clockAnnotationPath, error)))
        return fail("cannot export FAME clock annotations: " + error);
      llvm::outs() << "Channelized CIRCT FAME target clock in "
                   << clockIRPath << '\n';

      // FAME latches each target clock's incoming token on a finishing host
      // cycle. This register controls the later abstract clock gate.
      auto clockModel = dyn_cast<FModuleOp>(clockGroup->module.getOperation());
      if (!clockModel)
        return fail("FAME target clock model is not an internal module");
      auto clockControls = goldengate::constructFAMEHubClockControls(
          circuit, clockModel, clockGroup->name, *clockDomains, error);
      if (!clockControls)
        return fail(error);
      std::map<std::string, mlir::Value> inputClockEnables;
      for (const auto &control : *clockControls)
        inputClockEnables.emplace(control.modelClockName, control.inputEnable);
      if (failed(mlir::verify(*module)))
        return fail("FAME target clock gate produced invalid FIRRTL IR");
      llvm::SmallString<256> clockGateIRPath(outputDir);
      llvm::sys::path::append(clockGateIRPath, "post-fame-clock-gate.mlir");
      std::error_code clockGateWriteError = emitDebugSnapshot(
          module->getOperation(), clockGateIRPath, emitDebugSnapshots);
      if (clockGateWriteError)
        return fail("cannot write FAME clock-gate MLIR: " +
                    clockGateWriteError.message());
      llvm::outs() << "Gated the CIRCT FAME target clock in "
                   << clockGateIRPath << '\n';

      // Convert every selected data input. Selection is captured before any
      // port mutation; each iteration rebuilds bindings from retained targets.
      // Channel names, payload sizes and ordinals carry no selection semantics.
      llvm::SmallVector<std::string> convertedInputs;
      unsigned channelIndex = 0;
      for (const auto &selectedInput : selectedInputs) {
      auto dataHierarchy = goldengate::analyzeTopHierarchy(circuit, error);
      if (!dataHierarchy)
        return fail("FAME data hierarchy: " + error);
      auto dataAnnotations =
          circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations");
      std::optional<goldengate::GGChannelConnection> dataChannel;
      llvm::SmallVector<goldengate::ModelPortGroup> dataGroups;
      {
      // This index covers only the read-only annotation batch. Rebuild it
      // after every channel rewrite so port positions always reflect the IR.
      goldengate::AnnotationTargetIndex targets(circuit);
      for (auto attr : dataAnnotations) {
        Annotation annotation(attr);
        if (!annotation.isClass(goldengate::AnnotationClasses::ChannelConnection))
          continue;
        auto name = annotation.getMember<mlir::StringAttr>("globalName");
        if (!name || name.getValue() != selectedInput.globalName)
          continue;
        auto candidate = goldengate::analyzeChannelConnection(
            circuit, annotation, error, &targets);
        if (!candidate)
          return fail("FAME data channel: " + error);
        if (dataChannel || candidate->kind != selectedInput.kind ||
            candidate->sinks.size() != selectedInput.fieldCount)
          return fail("FAME input selection changed during channelization: " +
                      selectedInput.globalName);
        dataChannel = std::move(*candidate);
      }
      if (!dataChannel)
        return fail("selected FAME input channel is missing: " +
                    selectedInput.globalName);
      for (auto attr : dataAnnotations) {
        Annotation annotation(attr);
        if (!annotation.isClass(goldengate::AnnotationClasses::ChannelPorts))
          continue;
        auto group = goldengate::analyzeModelPortGroup(circuit, annotation,
                                                       error, &targets);
        if (!group)
          return fail("FAME data model ports: " + error);
        dataGroups.push_back(std::move(*group));
      }
      }
      auto dataBindings = goldengate::bindChannelToModels(
          *dataChannel, *dataHierarchy, dataGroups, error);
      if (!dataBindings || dataBindings->size() != 1)
        return fail("FAME data model binding: " + error);
      auto dataGroup = *dataBindings->front().portGroup;
      if (dataGroup.name != selectedInput.localName ||
          dataGroup.module.getOperation() != selectedOutputModel.getOperation() ||
          dataGroup.direction != Direction::In ||
          dataGroup.ports.size() != dataChannel->sinks.size())
        return fail("FAME input model port count differs from its channel");
      llvm::SmallVector<goldengate::GGChannelConnection, 0> dataChannels;
      dataChannels.push_back(*dataChannel);
      llvm::SmallVector<FModuleLike> dataModels{dataGroup.module};
      auto dataPlan = goldengate::analyzeFAMEPorts(
          *dataHierarchy, *dataBindings, dataChannels, dataModels, error);
      if (!dataPlan || dataPlan->sinks.size() != 1)
        return fail("FAME data port plan: " + error);
      auto newTopData = dataPlan->sinks[0].portName;
      auto newModelData = dataGroup.name + "_sink";
      struct InputRename {
        std::string oldTop, newTop, oldModel, newModel;
      };
      llvm::SmallVector<InputRename> dataRenames;
      auto inputField = [](llvm::StringRef name, llvm::StringRef channel) {
        while (!name.empty() && !channel.empty() &&
               name.front() == channel.front()) {
          name = name.drop_front();
          channel = channel.drop_front();
        }
        return name;
      };
      for (unsigned modelPort : dataBindings->front().instancePorts) {
        std::optional<unsigned> topPort;
        for (const auto &connection : dataHierarchy->connections)
          if (connection.instance == dataBindings->front().instance &&
              connection.instancePort == modelPort) {
            if (topPort)
              return fail("FAME input has multiple top connections");
            topPort = connection.topPort;
          }
        if (!topPort)
          return fail("FAME input has no top connection");
        auto oldTop = dataHierarchy->top.getPortName(*topPort);
        auto oldModel = dataGroup.module.getPortName(modelPort);
        auto topField = dataBindings->front().instancePorts.size() == 1
                            ? std::string()
                            : ("." + inputField(oldTop, dataChannel->name).str());
        auto modelField = dataBindings->front().instancePorts.size() == 1
                              ? std::string()
                              : ("." + inputField(oldModel, dataGroup.name).str());
        dataRenames.push_back({
            prefix + dataHierarchy->top.getName().str() + ">" + oldTop.str(),
            prefix + dataHierarchy->top.getName().str() + ">" + newTopData +
                ".bits" + topField,
            prefix + dataGroup.module.getName().str() + ">" + oldModel.str(),
            prefix + dataGroup.module.getName().str() + ">" + newModelData +
                ".bits" + modelField});
      }
      if (failed(goldengate::rewriteFAMEInputChannel(
              *dataHierarchy, dataPlan->sinks[0], error)))
        return fail("FAME data input channel " + dataChannel->name + ": " +
                    error);
      llvm::SmallVector<mlir::Attribute> rewrittenDataAnnotations;
      unsigned dataTopRenames = 0, dataModelRenames = 0;
      unsigned dataReadySinkRenames = 0, dataValidSinkRenames = 0;
      for (auto attr : dataAnnotations) {
        Annotation annotation(attr);
        if (annotation.isClass(goldengate::AnnotationClasses::ChannelConnection)) {
          for (const auto &rename : dataRenames)
            dataTopRenames += renameClock(annotation, "sinks", rename.oldTop,
                                          rename.newTop);
          if (auto info = annotation.getMember<mlir::DictionaryAttr>("channelInfo")) {
            mlir::NamedAttrList updatedInfo(info);
            for (const auto &rename : dataRenames) {
              if (auto readySink = info.getAs<mlir::StringAttr>("readySink");
                  readySink && readySink.getValue() == rename.oldTop) {
                updatedInfo.set("readySink",
                                mlir::StringAttr::get(&context, rename.newTop));
                ++dataReadySinkRenames;
              }
              if (auto validSink = info.getAs<mlir::StringAttr>("validSink");
                  validSink && validSink.getValue() == rename.oldTop) {
                updatedInfo.set("validSink",
                                mlir::StringAttr::get(&context, rename.newTop));
                ++dataValidSinkRenames;
              }
            }
            annotation.setMember("channelInfo", updatedInfo.getDictionary(&context));
          }
        }
        if (annotation.isClass(goldengate::AnnotationClasses::ChannelPorts))
          for (const auto &rename : dataRenames)
            dataModelRenames += renameClock(annotation, "ports",
                                            rename.oldModel, rename.newModel);
        rewrittenDataAnnotations.push_back(annotation.getAttr());
      }
      if (dataTopRenames != dataChannel->sinks.size() ||
          dataModelRenames != dataGroup.ports.size() ||
          dataReadySinkRenames !=
              (dataChannel->kind == goldengate::ChannelKind::DecoupledReverse) ||
          dataValidSinkRenames !=
              (dataChannel->kind == goldengate::ChannelKind::DecoupledForward))
        return fail("FAME data channel annotation targets were not unique");
      circuit->setAttr("rawAnnotations",
                       mlir::ArrayAttr::get(&context, rewrittenDataAnnotations));
      for (const auto &rename : dataRenames)
        if (enableAutoILA && (failed(goldengate::transferFAMEPortDebugTargets(
                circuit, rename.oldTop, rename.newTop, error)) ||
            failed(goldengate::transferFAMEPortDebugTargets(
                circuit, rename.oldModel, rename.newModel, error))))
          return fail("FAME input debug target transfer: " + error);
      if (emitDebugSnapshots && failed(mlir::verify(*module)))
        return fail("FAME data channel produced invalid FIRRTL IR");
      llvm::SmallString<256> dataIRPath(outputDir);
      llvm::SmallString<256> dataAnnotationPath(outputDir);
      std::string ordinal = channelIndex == 0   ? "first"
                                : channelIndex == 1 ? "second"
                                : channelIndex == 2 ? "third"
                                : channelIndex == 3 ? "fourth"
                                : channelIndex == 4 ? "fifth"
                                : channelIndex == 5 ? "sixth"
                                : channelIndex == 6 ? "seventh"
                                : channelIndex == 7 ? "eighth"
                                : channelIndex == 8 ? "ninth"
                                : channelIndex == 9 ? "tenth"
                                : channelIndex == 10 ? "eleventh"
                                : channelIndex == 11 ? "twelfth"
                                : channelIndex == 12 ? "thirteenth"
                                : channelIndex == 13 ? "fourteenth"
                                : channelIndex == 14 ? "fifteenth"
                                : channelIndex == 15 ? "sixteenth"
                                : channelIndex == 16 ? "seventeenth"
                                                     : std::to_string(channelIndex + 1);
      llvm::sys::path::append(
          dataIRPath, "post-fame-" + ordinal + "-input-channel.mlir");
      llvm::sys::path::append(
          dataAnnotationPath, "post-fame-" + ordinal + "-input-channel.json");
      std::error_code dataWriteError = emitDebugSnapshot(
          module->getOperation(), dataIRPath, emitDebugSnapshots);
      if (dataWriteError)
        return fail("cannot write FAME data-channel MLIR: " +
                    dataWriteError.message());
      if (failed(goldengate::emitFAMEAnnotations(
              circuit, dataAnnotationPath, error)))
        return fail("cannot export FAME data annotations: " + error);
      llvm::outs() << "Channelized CIRCT FAME input " << dataChannel->name
                   << " in " << dataIRPath << '\n';

      // A clocked input begins fired so that reset cannot consume a token
      // before the first clock token establishes its target-cycle enable.
      auto dataModel = dyn_cast<FModuleOp>(dataGroup.module.getOperation());
      if (!dataModel || dataModel != clockModel)
        return fail("FAME input is not in the target clock model");
      auto inputClockName = channelClockName(dataChannel->name, dataGroup.name,
                                             Direction::In);
      auto inputEnable = inputClockName ? inputClockEnables.find(*inputClockName)
                                       : inputClockEnables.end();
      if (inputEnable == inputClockEnables.end())
        return fail("FAME input has no captured hub clock domain");
      llvm::SmallVector<goldengate::FAMEFiredChannel> thisInput{
          {dataGroup.name, true, inputEnable->second}};
      if (failed(goldengate::ensureFAMEFiredRegisters(
              dataModel, thisInput, error)))
        return fail("FAME input fired register: " + error);
      llvm::SmallVector<std::string> thisInputNames{dataGroup.name};
      if (failed(goldengate::rewriteFAMEInputReadies(
              dataModel, thisInputNames, error)))
        return fail("FAME input ready: " + error);
      if (failed(goldengate::rewriteFAMEFiredStates(
              dataModel, thisInput, error)))
        return fail("FAME input fired state: " + error);
      if (emitDebugSnapshots && failed(mlir::verify(*module)))
        return fail("FAME input controls produced invalid FIRRTL IR");
      llvm::SmallString<256> dataControlIRPath(outputDir);
      llvm::sys::path::append(dataControlIRPath,
                              "post-fame-" + ordinal + "-input-control.mlir");
      std::error_code dataControlWriteError = emitDebugSnapshot(
          module->getOperation(), dataControlIRPath, emitDebugSnapshots);
      if (dataControlWriteError)
        return fail("cannot write FAME input control MLIR: " +
                    dataControlWriteError.message());
      llvm::outs() << "Added CIRCT FAME input controls for "
                   << dataChannel->name << " in " << dataControlIRPath << '\n';
      convertedInputs.push_back(dataGroup.name);
      ++channelIndex;
      }

      // Baseline compilation verifies the whole circuit at phase boundaries;
      // scanning every untouched target definition twice per channel makes
      // large traced models prohibitively expensive. Debug snapshots retain
      // the per-channel checks above as well as this complete phase check.
      // Retain the input-only cycle equation as a verified intermediate
      // boundary before any output is converted. The output must join this
      // equation when its fired and valid rules are installed.
      llvm::SmallVector<std::string> noOutputChannels;
      if (failed(goldengate::rewriteFAMEFinishing(
              clockModel, convertedInputs, noOutputChannels, clockGroup->name,
              error)))
        return fail("FAME partial cycle completion: " + error);
      if (failed(mlir::verify(*module)))
        return fail("FAME partial cycle completion produced invalid FIRRTL IR");
      llvm::SmallString<256> finishingIRPath(outputDir);
      llvm::sys::path::append(finishingIRPath,
                              convertedInputs.size() == 17
                                  ? "post-fame-seventeen-input-finishing.mlir"
                                  : "post-fame-input-finishing.mlir");
      std::error_code finishingWriteError = emitDebugSnapshot(
          module->getOperation(), finishingIRPath, emitDebugSnapshots);
      if (finishingWriteError)
        return fail("cannot write partial FAME finishing MLIR: " +
                    finishingWriteError.message());
      llvm::outs() << "Wired partial CIRCT FAME cycle completion in "
                   << finishingIRPath << '\n';

      // Resolve hierarchy after each mutation; selections contain no stale
      // model port indices or pointers. Artifact ordinals carry no semantics.
      llvm::SmallVector<std::string> convertedOutputs;
      unsigned outputIndex = 0;
      for (const auto &selectedOutput : selectedOutputs) {
      const auto &outputName = selectedOutput.globalName;
      const auto expectedFields = selectedOutput.fieldCount;
      const auto expectedKind = selectedOutput.kind;
      const auto outputOrdinal = std::to_string(++outputIndex);
      auto outputHierarchy = goldengate::analyzeTopHierarchy(circuit, error);
      if (!outputHierarchy)
        return fail("FAME output hierarchy: " + error);
      auto outputAnnotations =
          circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations");
      std::optional<goldengate::GGChannelConnection> outputChannel;
      llvm::SmallVector<goldengate::ModelPortGroup> outputGroups;
      {
      goldengate::AnnotationTargetIndex targets(circuit);
      for (auto attr : outputAnnotations) {
        Annotation annotation(attr);
        if (annotation.isClass(goldengate::AnnotationClasses::ChannelConnection)) {
          auto name = annotation.getMember<mlir::StringAttr>("globalName");
          if (name && name.getValue() == outputName) {
            outputChannel = goldengate::analyzeChannelConnection(
                circuit, annotation, error, &targets);
            if (!outputChannel)
              return fail("FAME output channel: " + error);
          }
        } else if (annotation.isClass(goldengate::AnnotationClasses::ChannelPorts)) {
          auto group = goldengate::analyzeModelPortGroup(circuit, annotation,
                                                        error, &targets);
          if (!group)
            return fail("FAME output model ports: " + error);
          outputGroups.push_back(std::move(*group));
        }
      }
      }
      if (!outputChannel || outputChannel->kind != expectedKind ||
          outputChannel->sources.size() != expectedFields)
        return fail("FAME output payload count or kind changed");
      auto outputBindings = goldengate::bindChannelToModels(
          *outputChannel, *outputHierarchy, outputGroups, error);
      if (!outputBindings || outputBindings->size() != 1)
        return fail("FAME output model binding: " + error);
      auto outputGroup = *outputBindings->front().portGroup;
      if (outputGroup.module.getOperation() != selectedOutputModel.getOperation() ||
          outputGroup.name != selectedOutput.localName)
        return fail("FAME output model binding changed: " + outputName);
      llvm::SmallVector<goldengate::GGChannelConnection, 0> oneOutput{
          *outputChannel};
      llvm::SmallVector<FModuleLike> outputModels{outputGroup.module};
      auto outputPlan = goldengate::analyzeFAMEPorts(
          *outputHierarchy, *outputBindings, oneOutput, outputModels, error);
      if (!outputPlan || outputPlan->sources.size() != 1)
        return fail("FAME output port plan: " + error);
      const auto &outputPort = outputPlan->sources.front();
      struct OutputRename {
        std::string oldTop, newTop, oldModel, newModel;
      };
      llvm::SmallVector<OutputRename> outputRenames;
      auto removeCommonPrefix = [](llvm::StringRef name, llvm::StringRef channel) {
        while (!name.empty() && !channel.empty() &&
               name.front() == channel.front()) {
          name = name.drop_front();
          channel = channel.drop_front();
        }
        return name;
      };
      for (unsigned modelPort : outputBindings->front().instancePorts) {
        std::set<unsigned> topPorts;
        for (const auto &connection : outputHierarchy->connections)
          if (connection.instance == outputBindings->front().instance &&
              connection.instancePort == modelPort) {
            topPorts.insert(connection.topPort);
          }
        if (topPorts.empty())
          return fail("FAME output has no top connection");
        // Top targets rename per alias; the common model target renames once.
        bool firstAlias = true;
        for (unsigned topPort : topPorts) {
          auto oldTop = outputHierarchy->top.getPortName(topPort);
          auto oldModel = outputGroup.module.getPortName(modelPort);
          std::string topField;
          if (expectedFields > 1) {
            auto field = goldengate::getFAMEOutputAliasField(
                *outputHierarchy, outputPort, modelPort, topPort, error);
            if (!field) return fail("FAME output alias: " + error);
            topField = "." + *field;
          }
          auto modelField = outputBindings->front().instancePorts.size() == 1
                                ? std::string()
                                : ("." + removeCommonPrefix(oldModel, outputGroup.name).str());
          outputRenames.push_back({
              prefix + outputHierarchy->top.getName().str() + ">" + oldTop.str(),
              prefix + outputHierarchy->top.getName().str() + ">" +
                  outputPort.portName + ".bits" + topField,
              firstAlias ? prefix + outputGroup.module.getName().str() + ">" + oldModel.str()
                         : std::string(),
              prefix + outputGroup.module.getName().str() + ">" +
                  outputGroup.name + "_source.bits" + modelField});
          firstAlias = false;
        }
      }
      if (failed(goldengate::rewriteFAMEOutputChannel(
              *outputHierarchy, outputPort, error)))
        return fail("FAME output channel: " + error);
      llvm::SmallVector<mlir::Attribute> rewrittenOutputAnnotations;
      unsigned outputTopRenames = 0, outputModelRenames = 0;
      unsigned outputValidRenames = 0, outputReadyRenames = 0;
      for (auto attr : outputAnnotations) {
        Annotation annotation(attr);
        if (annotation.isClass(goldengate::AnnotationClasses::ChannelConnection)) {
          for (const auto &rename : outputRenames)
            outputTopRenames += renameClock(annotation, "sources",
                                            rename.oldTop, rename.newTop);
          if (auto info = annotation.getMember<mlir::DictionaryAttr>("channelInfo")) {
            mlir::NamedAttrList updated(info);
            for (const auto &rename : outputRenames)
              if (auto valid = info.getAs<mlir::StringAttr>("validSource");
                  valid && valid.getValue() == rename.oldTop) {
                updated.set("validSource",
                            mlir::StringAttr::get(&context, rename.newTop));
                ++outputValidRenames;
              }
            for (const auto &rename : outputRenames)
              if (auto ready = info.getAs<mlir::StringAttr>("readySource");
                  ready && ready.getValue() == rename.oldTop) {
                updated.set("readySource",
                            mlir::StringAttr::get(&context, rename.newTop));
                ++outputReadyRenames;
              }
            annotation.setMember("channelInfo", updated.getDictionary(&context));
          }
        }
        if (annotation.isClass(goldengate::AnnotationClasses::ChannelPorts))
          for (const auto &rename : outputRenames)
            outputModelRenames += renameClock(annotation, "ports",
                                              rename.oldModel, rename.newModel);
        rewrittenOutputAnnotations.push_back(annotation.getAttr());
      }
      if (outputTopRenames != expectedFields * (1 + selectedOutput.globalAliases.size()) ||
          outputModelRenames != expectedFields ||
          outputValidRenames != selectedOutput.countBranches(
                                   goldengate::ChannelKind::DecoupledForward) ||
          outputReadyRenames != selectedOutput.countBranches(
                                   goldengate::ChannelKind::DecoupledReverse))
        return fail("FAME output annotation targets were not unique");
      circuit->setAttr("rawAnnotations", mlir::ArrayAttr::get(
          &context, rewrittenOutputAnnotations));
      for (const auto &rename : outputRenames)
        if (enableAutoILA && (failed(goldengate::transferFAMEPortDebugTargets(
                circuit, rename.oldTop, rename.newTop, error)) ||
            (!rename.oldModel.empty() && failed(goldengate::transferFAMEPortDebugTargets(
                circuit, rename.oldModel, rename.newModel, error)))))
          return fail("FAME output debug target transfer: " + error);
      if (emitDebugSnapshots && failed(mlir::verify(*module)))
        return fail("FAME output produced invalid FIRRTL IR");
      llvm::SmallString<256> outputIRPath(outputDir), outputAnnotationPath(outputDir);
      llvm::sys::path::append(outputIRPath,
                              "post-fame-" + outputOrdinal + "-output-channel.mlir");
      llvm::sys::path::append(outputAnnotationPath,
                              "post-fame-" + outputOrdinal + "-output-channel.json");
      std::error_code outputWriteError = emitDebugSnapshot(
          module->getOperation(), outputIRPath, emitDebugSnapshots);
      if (outputWriteError)
        return fail("cannot write FAME output MLIR: " +
                    outputWriteError.message());
      if (failed(goldengate::emitFAMEAnnotations(
              circuit, outputAnnotationPath, error)))
        return fail("cannot export FAME output annotations: " + error);
      llvm::outs() << "Channelized CIRCT FAME output " << outputChannel->name
                   << " in " << outputIRPath << '\n';

      llvm::SmallVector<goldengate::FAMEFiredChannel> thisOutputFired{
          {outputGroup.name, false, {}}};
      auto outputClockName = channelClockName(outputChannel->name,
                                              outputGroup.name, Direction::Out);
      if (!outputClockName)
        return fail("FAME output has no captured hub clock domain");
      mlir::Value outputClockEnable = goldengate::lookupFAMEClockEnable(
          clockModel, *outputClockName, error);
      if (!outputClockEnable)
        return fail("FAME output clock enable: " + error);
      thisOutputFired.front().clockDomainEnable = outputClockEnable;
      if (failed(goldengate::ensureFAMEFiredRegisters(
              clockModel, thisOutputFired, error)))
        return fail("FAME output fired register: " + error);
      llvm::SmallVector<goldengate::LocalChannelDependency> thisOutputDeps{
          selectedOutput.dependency};
      if (failed(goldengate::rewriteFAMEOutputValids(
              clockModel, thisOutputDeps, error)))
        return fail("FAME output valid: " + error);
      if (failed(goldengate::rewriteFAMEFiredStates(
              clockModel, thisOutputFired, error)))
        return fail("FAME output fired state: " + error);
      convertedOutputs.push_back(outputGroup.name);
      // Fired/valid rewrites refer to the finishing wire, not its driver.
      // Build its complete equation once after production channel conversion;
      // rebuilding every prefix leaves quadratic dead expression trees for
      // later rewrites to scan. Debug snapshots retain each intermediate
      // equation. The final rewrite still validates every converted channel,
      // and the complete output phase is verified below in both modes.
      if ((emitDebugSnapshots || outputIndex == selectedOutputs.size()) &&
          failed(goldengate::rewriteFAMEFinishing(
              clockModel, convertedInputs, convertedOutputs, clockGroup->name,
              error)))
        return fail("FAME output cycle completion: " + error);
      if (emitDebugSnapshots && failed(mlir::verify(*module)))
        return fail("FAME output controls produced invalid FIRRTL IR");
      llvm::SmallString<256> outputControlIRPath(outputDir);
      llvm::sys::path::append(outputControlIRPath,
                              "post-fame-" + outputOrdinal + "-output-control.mlir");
      std::error_code outputControlWriteError = emitDebugSnapshot(
          module->getOperation(), outputControlIRPath, emitDebugSnapshots);
      if (outputControlWriteError)
        return fail("cannot write FAME output controls: " +
                    outputControlWriteError.message());
      llvm::outs() << "Added CIRCT FAME output controls for "
                   << outputChannel->name << " in " << outputControlIRPath << '\n';
      }
      // Check the entire output phase before another transform can consume
      // its results, including when intermediate snapshots are disabled.
      if (failed(mlir::verify(*module)))
        return fail("FAME output controls produced invalid FIRRTL IR");
      // Direct bridge paths have no model binding. SFC channelizes those
      // separately from transformed model inputs/outputs, before channel queues.
      unsigned bridgeLoopbacks = 0;
      if (failed(goldengate::channelizeFAMEBridgeLoopbacks(
              circuit, bridgeLoopbacks, error)))
        return fail("FAME bridge loopback channels: " + error);
      if (failed(mlir::verify(*module)))
        return fail("FAME bridge loopback channels produced invalid FIRRTL IR");
      if (bridgeLoopbacks)
        llvm::outs() << "Channelized " << bridgeLoopbacks
                     << " direct CIRCT bridge loopback paths\n";
      // All output payload, valid, fired and finishing rewrites are complete.
      if (failed(goldengate::addRemainingFanoutAnnotations(circuit, error)))
        return fail("FAME remaining fanout annotations: " + error);
      llvm::SmallString<256> fanoutAnnotationPath(outputDir);
      llvm::sys::path::append(fanoutAnnotationPath, "post-fame-remaining-fanout.json");
      if (failed(goldengate::emitFAMEAnnotations(circuit, fanoutAnnotationPath, error)))
        return fail("cannot export FAME remaining fanout annotations: " + error);
      // Print hosts consume these scalar latency-zero tokens directly, using
      // the retained constructors and channel mappings. Stop before global
      // simulator wrappers, MMIO allocation, streams and driver collateral.
      if (stopAfterPrintHostBinding) return emitPrintPayloadBoundary();

      // Create scalar boundary queues from the post-FAME channel annotations.
      // Equal (payload width, latency) pairs share a module definition.
      if (failed(goldengate::addFAMEBoundaryPipeChannels(circuit, error)))
        return fail("FAME simulator PipeChannel: " + error);
      if (failed(mlir::verify(*module)))
        return fail("FAME simulator PipeChannel produced invalid FIRRTL IR");
      llvm::SmallString<256> pipeIRPath(outputDir);
      llvm::sys::path::append(pipeIRPath, "post-fame-first-pipe.mlir");
      std::error_code pipeWriteError = emitDebugSnapshot(
          module->getOperation(), pipeIRPath, emitDebugSnapshots);
      if (pipeWriteError)
        return fail("cannot write FAME simulator PipeChannel: " +
                    pipeWriteError.message());
      llvm::outs() << "Materialized CIRCT FAME boundary PipeChannels in "
                   << pipeIRPath << '\n';
      if (failed(goldengate::addFAMEPipeWrapper(circuit, error)))
        return fail("FAME PipeChannel simulator wrapper: " + error);
      if (failed(mlir::verify(*module)))
        return fail("FAME PipeChannel wrapper produced invalid FIRRTL IR");
      llvm::SmallString<256> wrapperIRPath(outputDir);
      llvm::sys::path::append(wrapperIRPath,
                              "post-fame-first-pipe-wrapper.mlir");
      std::error_code wrapperWriteError = emitDebugSnapshot(
          module->getOperation(), wrapperIRPath, emitDebugSnapshots);
      if (wrapperWriteError)
        return fail("cannot write FAME PipeChannel wrapper: " +
                    wrapperWriteError.message());
      llvm::outs() << "Connected CIRCT FAME boundary PipeChannels in "
                   << wrapperIRPath << '\n';
      if (failed(goldengate::addFAMEBoundaryReadyValidChannels(circuit, error)))
        return fail("FAME ReadyValidChannel: " + error);
      if (failed(mlir::verify(*module)))
        return fail("FAME ReadyValidChannel produced invalid FIRRTL IR");
      llvm::SmallString<256> readyValidIRPath(outputDir);
      llvm::sys::path::append(readyValidIRPath, "post-fame-ready-valid-wrapper.mlir");
      std::error_code readyValidWriteError = emitDebugSnapshot(
          module->getOperation(), readyValidIRPath, emitDebugSnapshots);
      if (readyValidWriteError)
        return fail("cannot write ReadyValidChannel wrapper: " + readyValidWriteError.message());
      llvm::outs() << "Connected CIRCT FAME boundary ReadyValidChannels in "
                   << readyValidIRPath << '\n';
      if (failed(goldengate::addFAMEClockChannel(circuit, error)))
        return fail("FAME clock channel: " + error);
      if (failed(mlir::verify(*module)))
        return fail("FAME clock channel produced invalid FIRRTL IR");
      llvm::SmallString<256> clockWrapperIRPath(outputDir);
      llvm::sys::path::append(clockWrapperIRPath, "post-fame-clock-wrapper.mlir");
      std::error_code clockWrapperWriteError = emitDebugSnapshot(
          module->getOperation(), clockWrapperIRPath, emitDebugSnapshots);
      if (clockWrapperWriteError)
        return fail("cannot write clock channel wrapper: " + clockWrapperWriteError.message());
      llvm::outs() << "Connected CIRCT FAME Boolean clock tokens in "
                   << clockWrapperIRPath << '\n';
      if (failed(goldengate::activateFAMEPipeWrapper(circuit, error)))
        return fail("FAME PipeChannel wrapper activation: " + error);
      if (failed(mlir::verify(*module)))
        return fail("active FAME PipeChannel wrapper produced invalid FIRRTL IR");
      llvm::SmallString<256> activeIRPath(outputDir), activeAnnotationPath(outputDir);
      llvm::sys::path::append(activeIRPath,
                              "post-fame-first-pipe-active-wrapper.mlir");
      llvm::sys::path::append(activeAnnotationPath,
                              "post-fame-first-pipe-active-wrapper-all.json");
      std::error_code activeWriteError = emitDebugSnapshot(
          module->getOperation(), activeIRPath, emitDebugSnapshots);
      if (activeWriteError)
        return fail("cannot write active FAME PipeChannel wrapper: " +
                    activeWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, activeAnnotationPath,
                                                error)))
        return fail("cannot write active FAME wrapper annotations: " + error);
      llvm::outs() << "Activated CIRCT FAME PipeChannel wrapper in "
                   << activeIRPath << '\n';
      } // Selected SRAM and baseline FAME paths share all host/platform stages.
      bool hasCPUStreams = false;
      if (isVitis) {
        if (failed(goldengate::assembleVitisSimulator(circuit, originalTargetName,
                                                     error, ctrlAddressBits)))
          return fail("ordinary FPGA-managed Vitis simulator: " + error);
        if (failed(mlir::verify(*module)))
          return fail("ordinary FPGA-managed Vitis simulator produced invalid FIRRTL IR");
        llvm::SmallString<256> vitisPath(outputDir), vitisAnnotations(outputDir);
        llvm::sys::path::append(vitisPath, "post-fame-vitis-platform.mlir");
        llvm::sys::path::append(vitisAnnotations, "post-fame-vitis-platform-all.json");
        if (auto ec = emitDebugSnapshot(module->getOperation(), vitisPath, emitDebugSnapshots))
          return fail("cannot write Vitis platform assembly: " + ec.message());
        if (failed(goldengate::emitAllAnnotations(circuit, vitisAnnotations, error)))
          return fail("Vitis platform annotations: " + error);
        llvm::outs() << "Assembled CIRCT ordinary FPGA-managed Vitis simulator in " << vitisPath << '\n';
      } else {
      if (enableSynthAsserts) {
        llvm::SmallVector<FModuleOp> assertionHosts;
        if (failed(goldengate::materializeAssertionBridgeHosts(
                circuit, ctrlAddressBits, 12, assertionHosts, error)) ||
            failed(goldengate::bindAssertionBridgeHosts(circuit, assertionHosts, error)))
          return fail("production assertion host construction: " + error);
        if (failed(mlir::verify(*module)))
          return fail("production assertion hosts produced invalid FIRRTL IR");
        llvm::outs() << "Bound " << assertionHosts.size()
                     << " assertion hosts to the complete simulator transport\n";
      }
      llvm::SmallVector<FModuleOp> productionCSVHosts;
      if (enableAutoCounterCSV) {
        if (failed(goldengate::materializeAutoCounterBridgeHosts(
                circuit, ctrlAddressBits, 12, productionCSVHosts, error)) ||
            failed(goldengate::bindAutoCounterBridgeHosts(circuit, productionCSVHosts, error)))
          return fail("production AutoCounter CSV host construction: " + error);
        if (failed(mlir::verify(*module)))
          return fail("production AutoCounter CSV hosts produced invalid FIRRTL IR");
        llvm::outs() << "Bound " << productionCSVHosts.size()
                     << " AutoCounter CSV hosts to the complete simulator transport\n";
      }
      llvm::SmallVector<FModuleOp> productionPrintHosts;
      if (enableSynthPrints) {
        llvm::SmallVector<FModuleOp> payloads, stages, controls;
        if (failed(goldengate::materializePrintBridgePayloads(circuit, payloads, error)) ||
            failed(goldengate::materializePrintBridgeTokenStages(circuit, payloads, stages, error)) ||
            failed(goldengate::materializePrintBridgeControls(circuit, payloads, stages, controls, error)) ||
            failed(goldengate::materializePrintBridgeHosts(circuit, controls, ctrlAddressBits, 12,
                                                         productionPrintHosts, error)) ||
            failed(goldengate::bindPrintBridgeHosts(circuit, productionPrintHosts, error)))
          return fail("production Print host construction: " + error);
        if (failed(mlir::verify(*module)))
          return fail("production Print hosts produced invalid FIRRTL IR");
        llvm::outs() << "Bound " << productionPrintHosts.size()
                     << " Print hosts to the complete simulator transport\n";
      }
      if (failed(goldengate::addClockBridge(circuit, error)))
        return fail("rational ClockBridge mapping: " + error);
      if (failed(mlir::verify(*module)))
        return fail("rational ClockBridge mapping produced invalid FIRRTL IR");
      llvm::SmallString<256> clockBridgeIRPath(outputDir), clockBridgeAnnotationPath(outputDir);
      llvm::sys::path::append(clockBridgeIRPath, "post-fame-clock-bridge.mlir");
      llvm::sys::path::append(clockBridgeAnnotationPath, "post-fame-clock-bridge-all.json");
      std::error_code clockBridgeWriteError = emitDebugSnapshot(
          module->getOperation(), clockBridgeIRPath, emitDebugSnapshots);
      if (clockBridgeWriteError)
        return fail("cannot write ClockBridge mapping: " + clockBridgeWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, clockBridgeAnnotationPath, error)))
        return fail("cannot write ClockBridge annotations: " + error);
      llvm::outs() << "Mapped CIRCT single-clock ClockBridge token producer in "
                   << clockBridgeIRPath << '\n';
      // Preserve the selected platform's control bus geometry at each
      // widget adapter, including the full F2 32-bit address space.
      if (failed(goldengate::mapClockBridgeControl(circuit, ctrlAddressBits, 12, error)))
        return fail("ClockBridge MCRFile mapping: " + error);
      if (failed(mlir::verify(*module)))
        return fail("ClockBridge MCRFile mapping produced invalid FIRRTL IR");
      llvm::SmallString<256> controlIRPath(outputDir), controlAnnotationPath(outputDir);
      llvm::sys::path::append(controlIRPath, "post-fame-clock-bridge-control.mlir");
      llvm::sys::path::append(controlAnnotationPath, "post-fame-clock-bridge-control-all.json");
      std::error_code controlWriteError = emitDebugSnapshot(
          module->getOperation(), controlIRPath, emitDebugSnapshots);
      if (controlWriteError)
        return fail("cannot write ClockBridge control mapping: " + controlWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, controlAnnotationPath, error)))
        return fail("cannot write ClockBridge control annotations: " + error);
      llvm::outs() << "Mapped CIRCT ClockBridge MCRFile transactions in " << controlIRPath << '\n';
      if (failed(goldengate::addResetPulseBridge(circuit, error)))
        return fail("ResetPulseBridge mapping: " + error);
      if (failed(mlir::verify(*module)))
        return fail("ResetPulseBridge mapping produced invalid FIRRTL IR");
      llvm::SmallString<256> resetIRPath(outputDir), resetAnnotationPath(outputDir);
      llvm::sys::path::append(resetIRPath, "post-fame-reset-pulse-bridge.mlir");
      llvm::sys::path::append(resetAnnotationPath, "post-fame-reset-pulse-bridge-all.json");
      std::error_code resetWriteError = emitDebugSnapshot(
          module->getOperation(), resetIRPath, emitDebugSnapshots);
      if (resetWriteError)
        return fail("cannot write ResetPulseBridge mapping: " + resetWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, resetAnnotationPath, error)))
        return fail("cannot write ResetPulseBridge annotations: " + error);
      llvm::outs() << "Mapped CIRCT ResetPulseBridge token producer in " << resetIRPath << '\n';
      if (failed(goldengate::mapResetPulseBridgeControl(circuit, ctrlAddressBits, 12, error)))
        return fail("ResetPulseBridge MCRFile mapping: " + error);
      if (failed(mlir::verify(*module)))
        return fail("ResetPulseBridge MCRFile mapping produced invalid FIRRTL IR");
      llvm::SmallString<256> resetControlIRPath(outputDir), resetControlAnnotationPath(outputDir);
      llvm::sys::path::append(resetControlIRPath, "post-fame-reset-pulse-bridge-control.mlir");
      llvm::sys::path::append(resetControlAnnotationPath, "post-fame-reset-pulse-bridge-control-all.json");
      std::error_code resetControlWriteError = emitDebugSnapshot(
          module->getOperation(), resetControlIRPath, emitDebugSnapshots);
      if (resetControlWriteError)
        return fail("cannot write ResetPulseBridge control mapping: " + resetControlWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, resetControlAnnotationPath, error)))
        return fail("cannot write ResetPulseBridge control annotations: " + error);
      llvm::outs() << "Mapped CIRCT ResetPulseBridge MCRFile transactions in "
                   << resetControlIRPath << '\n';
      bool hasUART = false, hasTSI = false, hasGroundTest = false;
      unsigned dmiCount;if(failed(goldengate::getDMIBridgeCount(circuit,dmiCount,error)))return fail("DMI constructor count: "+error);
      bool hasDMI=dmiCount!=0;
      for (auto attr : circuit->getAttrOfType<ArrayAttr>("rawAnnotations")) {
        auto row = dyn_cast<DictionaryAttr>(attr);
        hasUART |= row && row.getAs<StringAttr>("class") == goldengate::AnnotationClasses::BridgeIO &&
            row.getAs<StringAttr>("widgetClass") == "firechip.goldengateimplementations.UARTBridgeModule";
        hasTSI |= row && row.getAs<StringAttr>("class") == goldengate::AnnotationClasses::BridgeIO &&
            row.getAs<StringAttr>("widgetClass") == "firechip.goldengateimplementations.TSIBridgeModule";
        hasGroundTest |= row && row.getAs<StringAttr>("class") == goldengate::AnnotationClasses::BridgeIO &&
            row.getAs<StringAttr>("widgetClass") == "firechip.goldengateimplementations.GroundTestBridgeModule";
      }
      circuit->setAttr("goldengate.uartEnabled", mlir::BoolAttr::get(&context, hasUART));
      circuit->setAttr("goldengate.tsiEnabled", mlir::BoolAttr::get(&context, hasTSI));
      unsigned tsiCount=0;
      for(auto attr:circuit->getAttrOfType<ArrayAttr>("rawAnnotations")) if(auto row=dyn_cast<DictionaryAttr>(attr)) {
        auto cls=row.getAs<StringAttr>("class"),widget=row.getAs<StringAttr>("widgetClass");
        tsiCount+=cls && cls.getValue()==goldengate::AnnotationClasses::BridgeIO &&
          widget && widget.getValue()=="firechip.goldengateimplementations.TSIBridgeModule";
      }
      if(tsiCount>1)circuit->setAttr("goldengate.tsiCount",IntegerAttr::get(IntegerType::get(&context,32),tsiCount));
      if (hasUART) {
      if (failed(goldengate::addUARTSerialEngine(circuit, error)))
        return fail("UART serial mapping: " + error);
      if (failed(mlir::verify(*module)))
        return fail("UART serial mapping produced invalid FIRRTL IR");
      llvm::SmallString<256> uartIRPath(outputDir), uartAnnotationPath(outputDir);
      llvm::sys::path::append(uartIRPath, "post-fame-uart-serial.mlir");
      llvm::sys::path::append(uartAnnotationPath, "post-fame-uart-serial-all.json");
      std::error_code uartWriteError = emitDebugSnapshot(
          module->getOperation(), uartIRPath, emitDebugSnapshots);
      if (uartWriteError)
        return fail("cannot write UART serial mapping: " + uartWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, uartAnnotationPath, error)))
        return fail("cannot write UART serial annotations: " + error);
      llvm::outs() << "Mapped CIRCT UART serial engine in " << uartIRPath << '\n';
      if (failed(goldengate::addUARTByteQueues(circuit, error)))
        return fail("UART byte queue mapping: " + error);
      if (failed(mlir::verify(*module)))
        return fail("UART byte queue mapping produced invalid FIRRTL IR");
      llvm::SmallString<256> uartQueuesIRPath(outputDir), uartQueuesAnnotationPath(outputDir);
      llvm::sys::path::append(uartQueuesIRPath, "post-fame-uart-byte-queues.mlir");
      llvm::sys::path::append(uartQueuesAnnotationPath, "post-fame-uart-byte-queues-all.json");
      std::error_code uartQueuesWriteError = emitDebugSnapshot(
          module->getOperation(), uartQueuesIRPath, emitDebugSnapshots);
      if (uartQueuesWriteError)
        return fail("cannot write UART byte queues: " + uartQueuesWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, uartQueuesAnnotationPath, error)))
        return fail("cannot write UART byte queue annotations: " + error);
      llvm::outs() << "Mapped CIRCT UART byte queues in " << uartQueuesIRPath << '\n';
      if (failed(goldengate::addUARTMMIOBank(circuit, error)))
        return fail("UART MMIO bank: " + error);
      if (failed(mlir::verify(*module)))
        return fail("UART MMIO bank produced invalid FIRRTL IR");
      llvm::SmallString<256> uartMMIOIRPath(outputDir), uartMMIOAnnotationPath(outputDir);
      llvm::sys::path::append(uartMMIOIRPath, "post-fame-uart-mmio.mlir");
      llvm::sys::path::append(uartMMIOAnnotationPath, "post-fame-uart-mmio-all.json");
      std::error_code uartMMIOWriteError = emitDebugSnapshot(
          module->getOperation(), uartMMIOIRPath, emitDebugSnapshots);
      if (uartMMIOWriteError)
        return fail("cannot write UART MMIO bank: " + uartMMIOWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, uartMMIOAnnotationPath, error)))
        return fail("cannot write UART MMIO bank annotations: " + error);
      llvm::outs() << "Mapped CIRCT UART MMIO bank in " << uartMMIOIRPath << '\n';
      if (failed(goldengate::mapUARTBridgeControl(circuit, ctrlAddressBits, 12, error)))
        return fail("UART MCRFile transactions: " + error);
      if (failed(mlir::verify(*module)))
        return fail("UART MCRFile transactions produced invalid FIRRTL IR");
      llvm::SmallString<256> uartControlIRPath(outputDir), uartControlAnnotationPath(outputDir);
      llvm::sys::path::append(uartControlIRPath, "post-fame-uart-control.mlir");
      llvm::sys::path::append(uartControlAnnotationPath, "post-fame-uart-control-all.json");
      std::error_code uartControlWriteError = emitDebugSnapshot(
          module->getOperation(), uartControlIRPath, emitDebugSnapshots);
      if (uartControlWriteError)
        return fail("cannot write UART MCRFile transactions: " + uartControlWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, uartControlAnnotationPath, error)))
        return fail("cannot write UART MCRFile transactions annotations: " + error);
      llvm::outs() << "Mapped CIRCT UART MCRFile transactions in " << uartControlIRPath << '\n';
      }
      if (failed(goldengate::addPeekPokeCycleEngine(circuit, error)))
        return fail("PeekPoke cycle engine: " + error);
      if (failed(mlir::verify(*module)))
        return fail("PeekPoke cycle engine produced invalid FIRRTL IR");
      llvm::SmallString<256> peekPokeIRPath(outputDir);
      llvm::sys::path::append(peekPokeIRPath, "post-fame-peek-poke-cycle.mlir");
      std::error_code peekPokeWriteError = emitDebugSnapshot(
          module->getOperation(), peekPokeIRPath, emitDebugSnapshots);
      if (peekPokeWriteError)
        return fail("cannot write PeekPoke cycle engine: " + peekPokeWriteError.message());
      llvm::SmallString<256> peekPokeAnnotationPath(outputDir);
      llvm::sys::path::append(peekPokeAnnotationPath, "post-fame-peek-poke-cycle-all.json");
      if (failed(goldengate::emitAllAnnotations(circuit, peekPokeAnnotationPath, error)))
        return fail("PeekPoke annotations: " + error);
      llvm::outs() << "Mapped CIRCT PeekPoke cycle scheduling in " << peekPokeIRPath << '\n';
      if (failed(goldengate::addPeekPokeMMIOBank(circuit, error)))
        return fail("PeekPoke STEP queue and MMIO bank: " + error);
      if (failed(mlir::verify(*module)))
        return fail("PeekPoke MMIO produced invalid FIRRTL IR");
      llvm::SmallString<256> peekPokeMMIOPath(outputDir), peekPokeMMIOAnnotations(outputDir);
      llvm::sys::path::append(peekPokeMMIOPath, "post-fame-peek-poke-mmio.mlir");
      llvm::sys::path::append(peekPokeMMIOAnnotations, "post-fame-peek-poke-mmio-all.json");
      std::error_code peekPokeMMIOError = emitDebugSnapshot(
          module->getOperation(), peekPokeMMIOPath, emitDebugSnapshots);
      if (peekPokeMMIOError)
        return fail("cannot write PeekPoke MMIO: " + peekPokeMMIOError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, peekPokeMMIOAnnotations, error)))
        return fail("PeekPoke MMIO annotations: " + error);
      llvm::outs() << "Mapped CIRCT PeekPoke STEP queue and MMIO bank in " << peekPokeMMIOPath << '\n';
      if (failed(goldengate::mapPeekPokeBridgeControl(circuit, ctrlAddressBits, 12, error)))
        return fail("PeekPoke MCRFile transactions: " + error);
      if (failed(mlir::verify(*module)))
        return fail("PeekPoke MCRFile transactions produced invalid FIRRTL IR");
      llvm::SmallString<256> peekPokeControlPath(outputDir), peekPokeControlAnnotations(outputDir);
      llvm::sys::path::append(peekPokeControlPath, "post-fame-peek-poke-control.mlir");
      llvm::sys::path::append(peekPokeControlAnnotations, "post-fame-peek-poke-control-all.json");
      std::error_code peekPokeControlError = emitDebugSnapshot(
          module->getOperation(), peekPokeControlPath, emitDebugSnapshots);
      if (peekPokeControlError)
        return fail("cannot write PeekPoke MCRFile transactions: " + peekPokeControlError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, peekPokeControlAnnotations, error)))
        return fail("PeekPoke MCRFile transactions annotations: " + error);
      llvm::outs() << "Mapped CIRCT PeekPoke MCRFile transactions in " << peekPokeControlPath << '\n';
      bool hasTracerV = false, hasCospike = false;
      unsigned blockDevCount = 0;
      bool hasCTC = false, hasNIC = false;
      for (auto attr : circuit->getAttrOfType<ArrayAttr>("rawAnnotations")) {
        auto row = dyn_cast<DictionaryAttr>(attr);
        hasTracerV |= row && row.getAs<StringAttr>("class") == goldengate::AnnotationClasses::BridgeIO &&
            row.getAs<StringAttr>("widgetClass") == "firechip.goldengateimplementations.TracerVBridgeModule";
        if (row && row.getAs<StringAttr>("class") == goldengate::AnnotationClasses::BridgeIO &&
            row.getAs<StringAttr>("widgetClass") == "firechip.goldengateimplementations.BlockDevBridgeModule")
          ++blockDevCount;
        hasCospike |= row && row.getAs<StringAttr>("class") == goldengate::AnnotationClasses::BridgeIO &&
            row.getAs<StringAttr>("widgetClass") == "firechip.goldengateimplementations.CospikeBridgeModule";
        hasCTC |= row && row.getAs<StringAttr>("class") == goldengate::AnnotationClasses::BridgeIO &&
            row.getAs<StringAttr>("widgetClass") == "firechip.goldengateimplementations.CTCBridgeModule";
        hasNIC |= row && row.getAs<StringAttr>("class") == goldengate::AnnotationClasses::BridgeIO &&
            row.getAs<StringAttr>("widgetClass") == "firechip.goldengateimplementations.SimpleNICBridgeModule";
      }
      circuit->setAttr("goldengate.blockDevEnabled", mlir::BoolAttr::get(&context, blockDevCount != 0));
      circuit->setAttr("goldengate.blockDevCount", mlir::IntegerAttr::get(
          mlir::IntegerType::get(&context, 32), blockDevCount));
      if (hasTracerV) {
      if (failed(goldengate::addTracerVTokenEngine(circuit, error)))
        return fail("TracerV token engine: " + error);
      if (failed(mlir::verify(*module)))
        return fail("TracerV token engine produced invalid FIRRTL IR");
      llvm::SmallString<256> tracerTokenPath(outputDir), tracerTokenAnnotations(outputDir);
      llvm::sys::path::append(tracerTokenPath, "post-fame-tracerv-token.mlir");
      llvm::sys::path::append(tracerTokenAnnotations, "post-fame-tracerv-token-all.json");
      std::error_code tracerTokenError = emitDebugSnapshot(
          module->getOperation(), tracerTokenPath, emitDebugSnapshots);
      if (tracerTokenError)
        return fail("cannot write TracerV token engine: " + tracerTokenError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, tracerTokenAnnotations, error)))
        return fail("TracerV token engine annotations: " + error);
      llvm::outs() << "Mapped CIRCT TracerV token acceptance and stream packing in " << tracerTokenPath << '\n';
      if (failed(goldengate::addTracerVTriggerConfig(circuit, error)))
        return fail("TracerV trigger configuration: " + error);
      if (failed(mlir::verify(*module)))
        return fail("TracerV trigger configuration produced invalid FIRRTL IR");
      llvm::SmallString<256> tracerConfigPath(outputDir), tracerConfigAnnotations(outputDir);
      llvm::sys::path::append(tracerConfigPath, "post-fame-tracerv-trigger.mlir");
      llvm::sys::path::append(tracerConfigAnnotations, "post-fame-tracerv-trigger-all.json");
      std::error_code tracerConfigError = emitDebugSnapshot(
          module->getOperation(), tracerConfigPath, emitDebugSnapshots);
      if (tracerConfigError)
        return fail("cannot write TracerV trigger configuration: " + tracerConfigError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, tracerConfigAnnotations, error)))
        return fail("TracerV trigger configuration annotations: " + error);
      llvm::outs() << "Mapped CIRCT TracerV trigger configuration in " << tracerConfigPath << '\n';
      if (failed(goldengate::mapTracerVBridgeControl(circuit, ctrlAddressBits, 12, error)))
        return fail("TracerV MCRFile transactions: " + error);
      if (failed(mlir::verify(*module)))
        return fail("TracerV MCRFile transactions produced invalid FIRRTL IR");
      llvm::SmallString<256> tracerControlPath(outputDir), tracerControlAnnotations(outputDir);
      llvm::sys::path::append(tracerControlPath, "post-fame-tracerv-control.mlir");
      llvm::sys::path::append(tracerControlAnnotations, "post-fame-tracerv-control-all.json");
      std::error_code tracerControlError = emitDebugSnapshot(
          module->getOperation(), tracerControlPath, emitDebugSnapshots);
      if (tracerControlError)
        return fail("cannot write TracerV MCRFile transactions: " + tracerControlError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, tracerControlAnnotations, error)))
        return fail("TracerV MCRFile transaction annotations: " + error);
      llvm::outs() << "Mapped CIRCT TracerV MCRFile transactions in " << tracerControlPath << '\n';
      if (failed(goldengate::addTracerVStreamQueue(circuit, error)))
        return fail("TracerV stream queue: " + error);
      if (failed(mlir::verify(*module)))
        return fail("TracerV stream queue produced invalid FIRRTL IR");
      llvm::SmallString<256> tracerQueuePath(outputDir), tracerQueueAnnotations(outputDir);
      llvm::sys::path::append(tracerQueuePath, "post-fame-tracerv-stream-queue.mlir");
      llvm::sys::path::append(tracerQueueAnnotations, "post-fame-tracerv-stream-queue-all.json");
      std::error_code tracerQueueError = emitDebugSnapshot(
          module->getOperation(), tracerQueuePath, emitDebugSnapshots);
      if (tracerQueueError)
        return fail("cannot write TracerV stream queue: " + tracerQueueError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, tracerQueueAnnotations, error)))
        return fail("TracerV stream queue annotations: " + error);
      llvm::outs() << "Buffered CIRCT TracerV CPU stream in " << tracerQueuePath << '\n';
      }
      if (failed(compileTimeNICLoopback
                     ? goldengate::addNICLoopbackPlatformQueues(circuit, error)
                     : goldengate::addNICTokenQueues(circuit, error)))
        return fail("NIC token queues: " + error);
      if (circuit.getName() == "GGNICTokenQueuesWrapper") {
        if (failed(mlir::verify(*module))) return fail("NIC token queues produced invalid FIRRTL IR");
        llvm::SmallString<256> nicPath(outputDir), nicAnnotations(outputDir);
        llvm::sys::path::append(nicPath, "post-fame-nic-token-queues.mlir");
        llvm::sys::path::append(nicAnnotations, "post-fame-nic-token-queues-all.json");
        std::error_code nicError = emitDebugSnapshot(
            module->getOperation(), nicPath, emitDebugSnapshots);
        if (nicError) return fail("cannot write NIC token queues: " + nicError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, nicAnnotations, error)))
          return fail("NIC token queue annotations: " + error);
        if (failed(goldengate::addNICPacketAdapters(circuit, error)))
          return fail("NIC packet adapters: " + error);
        if (failed(mlir::verify(*module))) return fail("NIC packet adapters produced invalid FIRRTL IR");
        llvm::SmallString<256> packetPath(outputDir), packetAnnotations(outputDir);
        llvm::sys::path::append(packetPath, "post-fame-nic-packet-adapters.mlir");
        llvm::sys::path::append(packetAnnotations, "post-fame-nic-packet-adapters-all.json");
        std::error_code packetError = emitDebugSnapshot(
            module->getOperation(), packetPath, emitDebugSnapshots);
        if (packetError) return fail("cannot write NIC packet adapters: " + packetError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, packetAnnotations, error)))
          return fail("NIC packet adapter annotations: " + error);
        if (failed(goldengate::addNICCPUStreamQueues(circuit, error)))
          return fail("NIC CPU stream queues: " + error);
        if (failed(mlir::verify(*module))) return fail("NIC CPU stream queues produced invalid FIRRTL IR");
        llvm::SmallString<256> streamQueuePath(outputDir), streamQueueAnnotations(outputDir);
        llvm::sys::path::append(streamQueuePath, "post-fame-nic-cpu-stream-queues.mlir");
        llvm::sys::path::append(streamQueueAnnotations, "post-fame-nic-cpu-stream-queues-all.json");
        std::error_code streamQueueError = emitDebugSnapshot(
            module->getOperation(), streamQueuePath, emitDebugSnapshots);
        if (streamQueueError) return fail("cannot write NIC CPU stream queues: " + streamQueueError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, streamQueueAnnotations, error)))
          return fail("NIC CPU stream queue annotations: " + error);
      }
      if (hasCospike) {
        if (failed(goldengate::attachCospikeTokenEngines(circuit, circuit.getName(),
                "GGCospikeTokenWrapper", error)))
          return fail("Cospike token engines: " + error);
        if (failed(mlir::verify(*module)))
          return fail("Cospike token engines produced invalid FIRRTL IR");
        llvm::SmallString<256> tokenPath(outputDir), tokenAnnotations(outputDir);
        llvm::sys::path::append(tokenPath, "post-fame-cospike-token.mlir");
        llvm::sys::path::append(tokenAnnotations, "post-fame-cospike-token-all.json");
        if (auto ec = emitDebugSnapshot(module->getOperation(), tokenPath, emitDebugSnapshots))
          return fail("cannot write Cospike token engines: " + ec.message());
        if (failed(goldengate::emitAllAnnotations(circuit, tokenAnnotations, error)))
          return fail("Cospike token annotations: " + error);
        if (failed(goldengate::attachCospikeStreamQueues(circuit, circuit.getName(),
                "GGCospikeStreamQueueWrapper", error)))
          return fail("Cospike stream queues: " + error);
        if (failed(mlir::verify(*module)))
          return fail("Cospike stream queues produced invalid FIRRTL IR");
        llvm::SmallString<256> queuePath(outputDir), queueAnnotations(outputDir);
        llvm::sys::path::append(queuePath, "post-fame-cospike-stream-queues.mlir");
        llvm::sys::path::append(queueAnnotations, "post-fame-cospike-stream-queues-all.json");
        if (auto ec = emitDebugSnapshot(module->getOperation(), queuePath, emitDebugSnapshots))
          return fail("cannot write Cospike stream queues: " + ec.message());
        if (failed(goldengate::emitAllAnnotations(circuit, queueAnnotations, error)))
          return fail("Cospike stream queue annotations: " + error);
        if (failed(goldengate::attachCospikeControls(circuit, ctrlAddressBits, 12, error)))
          return fail("Cospike empty control endpoints: " + error);
        if (failed(verify(*module))) return fail("Cospike empty controls produced invalid FIRRTL IR");
        llvm::outs() << "Mapped CIRCT Cospike token engines and buffered CPU streams in " << queuePath << '\n';
      }
      if (hasCTC) {
        if (failed(goldengate::attachCTCBridge(circuit, error)))
          return fail("CTC bridge: " + error);
        if (failed(mlir::verify(*module))) return fail("CTC bridge produced invalid FIRRTL IR");
      }
      SmallVector<goldengate::CPUStreamSourcePort> rocketStreams, cpuSinks;
      SmallVector<goldengate::CPUStreamCountPort> rocketCounts;
      if (failed(goldengate::deriveCPUStreamPorts(circuit, rocketStreams, cpuSinks, rocketCounts, error)))
        return fail("CPU stream catalog: " + error);
      if (!productionPrintHosts.empty() &&
          failed(goldengate::appendPrintBridgeCPUStreamPorts(circuit, rocketStreams, rocketCounts, error)))
        return fail("shared Print CPU stream catalog: " + error);
      hasCPUStreams = !rocketStreams.empty() || !cpuSinks.empty();
      // SFC omits the CPUManagedStreamEngine entirely when both lists are empty.
      if (hasCPUStreams) {
      if (failed(goldengate::addCPUStreamRead(circuit, rocketStreams, error)))
        return fail("CPU stream read transport: " + error);
      if (failed(mlir::verify(*module)))
        return fail("CPU stream read transport produced invalid FIRRTL IR");
      llvm::SmallString<256> cpuReadPath(outputDir), cpuReadAnnotations(outputDir);
      llvm::sys::path::append(cpuReadPath, "post-fame-cpu-stream-read.mlir");
      llvm::sys::path::append(cpuReadAnnotations, "post-fame-cpu-stream-read-all.json");
      std::error_code cpuReadError = emitDebugSnapshot(
          module->getOperation(), cpuReadPath, emitDebugSnapshots);
      if (cpuReadError)
        return fail("cannot write CPU stream read transport: " + cpuReadError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, cpuReadAnnotations, error)))
        return fail("CPU stream read transport annotations: " + error);
      llvm::outs() << "Mapped CIRCT CPU stream read transport in " << cpuReadPath << '\n';
      if (failed(goldengate::addCPUStreamCountBank(circuit, rocketCounts, error)))
        return fail("CPU stream count bank: " + error);
      if (failed(mlir::verify(*module)))
        return fail("CPU stream count bank produced invalid FIRRTL IR");
      llvm::SmallString<256> cpuCountPath(outputDir), cpuCountAnnotations(outputDir);
      llvm::sys::path::append(cpuCountPath, "post-fame-cpu-stream-count.mlir");
      llvm::sys::path::append(cpuCountAnnotations, "post-fame-cpu-stream-count-all.json");
      std::error_code cpuCountError = emitDebugSnapshot(
          module->getOperation(), cpuCountPath, emitDebugSnapshots);
      if (cpuCountError)
        return fail("cannot write CPU stream count bank: " + cpuCountError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, cpuCountAnnotations, error)))
        return fail("CPU stream count bank annotations: " + error);
      llvm::outs() << "Mapped CIRCT CPU stream count MMIO bank in " << cpuCountPath << '\n';
      if (!cpuSinks.empty()) {
        if (failed(goldengate::addCPUStreamWrite(circuit, cpuSinks, error)))
          return fail("CPU stream write transport: " + error);
        if (failed(mlir::verify(*module)))
          return fail("CPU stream write transport produced invalid FIRRTL IR");
        llvm::SmallString<256> writePath(outputDir), writeAnnotations(outputDir);
        llvm::sys::path::append(writePath, "post-fame-cpu-stream-write.mlir");
        llvm::sys::path::append(writeAnnotations, "post-fame-cpu-stream-write-all.json");
        std::error_code writeError = emitDebugSnapshot(
            module->getOperation(), writePath, emitDebugSnapshots);
        if (writeError) return fail("cannot write CPU stream write transport: " + writeError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, writeAnnotations, error)))
          return fail("CPU stream write transport annotations: " + error);
        llvm::outs() << "Mapped CIRCT CPU stream write transport in " << writePath << '\n';
        // Preserve independent SFC AXI4Buffer AW/W ingress and B response
        // timing on the live sink boundary before binding the NIC controls.
        if (failed(goldengate::addCPUStreamWriteBuffer(circuit, error)))
          return fail("NIC CPU AW/W buffers: " + error);
        if (failed(mlir::verify(*module)))
          return fail("NIC CPU AW/W buffers produced invalid FIRRTL IR");
        if (failed(goldengate::attachCPUStreamWriteResponseBuffer(
                circuit, "GGCPUStreamWriteBufferWrapper",
                "GGCPUStreamWriteResponseBufferWrapper", error)))
          return fail("NIC CPU B buffer: " + error);
        if (failed(mlir::verify(*module)))
          return fail("NIC CPU B buffer produced invalid FIRRTL IR");
        llvm::SmallString<256> bufferedPath(outputDir), bufferedAnnotations(outputDir);
        llvm::sys::path::append(bufferedPath, "post-fame-nic-cpu-write-buffered.mlir");
        llvm::sys::path::append(bufferedAnnotations, "post-fame-nic-cpu-write-buffered-all.json");
        std::error_code bufferedError = emitDebugSnapshot(
            module->getOperation(), bufferedPath, emitDebugSnapshots);
        if (bufferedError) return fail("cannot write NIC buffered CPU transport: " + bufferedError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, bufferedAnnotations, error)))
          return fail("NIC buffered CPU transport annotations: " + error);
        llvm::outs() << "Mapped CIRCT NIC CPU AW/W/B buffers in " << bufferedPath << '\n';
        // Read and write requests use independent address windows and counters.
        // Reuse the native AW address queue with separate AR state; R stores
        // complete id/data/last/response beats, advancing the selected source
        // on enqueue even while the host stalls a previously buffered response.
        // These wrappers preserve all other ports and recursively transfer
        // copied archive targets while retaining consumed AR/R owners inward.
        if (failed(goldengate::attachCPUStreamReadBuffer(
                circuit, "GGCPUStreamWriteResponseBufferWrapper",
                "GGNICCPUStreamReadBufferWrapper", error)))
          return fail("NIC CPU AR buffer: " + error);
        if (failed(mlir::verify(*module)))
          return fail("NIC CPU AR buffer produced invalid FIRRTL IR");
        if (failed(goldengate::attachCPUStreamResponseBuffer(
                circuit, "GGNICCPUStreamReadBufferWrapper",
                "GGNICCPUStreamResponseBufferWrapper", error)))
          return fail("NIC CPU R buffer: " + error);
        if (failed(mlir::verify(*module)))
          return fail("NIC CPU R buffer produced invalid FIRRTL IR");
        llvm::SmallString<256> duplexPath(outputDir), duplexAnnotations(outputDir);
        llvm::sys::path::append(duplexPath, "post-fame-nic-cpu-buffered.mlir");
        llvm::sys::path::append(duplexAnnotations, "post-fame-nic-cpu-buffered-all.json");
        std::error_code duplexError = emitDebugSnapshot(
            module->getOperation(), duplexPath, emitDebugSnapshots);
        if (duplexError) return fail("cannot write NIC buffered CPU transport: " + duplexError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, duplexAnnotations, error)))
          return fail("NIC buffered CPU transport annotations: " + error);
        llvm::outs() << "Mapped CIRCT NIC CPU AW/W/B/AR/R buffers in " << duplexPath << '\n';
        if (hasNIC) {
        if (failed(compileTimeNICLoopback
                       ? goldengate::addNICLoopbackMMIOBank(circuit, error)
                       : goldengate::addNICMMIOBank(circuit, error)))
          return fail("NIC decoded MMIO bank: " + error);
        if (failed(mlir::verify(*module)))
          return fail("NIC decoded MMIO bank produced invalid FIRRTL IR");
        llvm::SmallString<256> nicMMIOPath(outputDir), nicMMIOAnnotations(outputDir);
        llvm::sys::path::append(nicMMIOPath, "post-fame-nic-mmio.mlir");
        llvm::sys::path::append(nicMMIOAnnotations, "post-fame-nic-mmio-all.json");
        std::error_code nicMMIOError = emitDebugSnapshot(
            module->getOperation(), nicMMIOPath, emitDebugSnapshots);
        if (nicMMIOError) return fail("cannot write NIC decoded MMIO bank: " + nicMMIOError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, nicMMIOAnnotations, error)))
          return fail("NIC decoded MMIO annotations: " + error);
        llvm::outs() << "Mapped CIRCT NIC "
                     << (compileTimeNICLoopback ? "loopback done MMIO in " :
                         "five configuration registers and sampled done MMIO in ")
                     << nicMMIOPath << '\n';
        if (failed(goldengate::mapNICBridgeControl(circuit, ctrlAddressBits, 12, error)))
          return fail("NIC MCRFile transactions: " + error);
        if (failed(mlir::verify(*module)))
          return fail("NIC MCRFile produced invalid FIRRTL IR");
        llvm::SmallString<256> nicControlPath(outputDir), nicControlAnnotations(outputDir);
        llvm::sys::path::append(nicControlPath, "post-fame-nic-control.mlir");
        llvm::sys::path::append(nicControlAnnotations, "post-fame-nic-control-all.json");
        std::error_code nicControlError = emitDebugSnapshot(
            module->getOperation(), nicControlPath, emitDebugSnapshots);
        if (nicControlError) return fail("cannot write NIC control transport: " + nicControlError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, nicControlAnnotations, error)))
          return fail("NIC control transport annotations: " + error);
        llvm::outs() << "Mapped CIRCT NIC Nasti control transactions in " << nicControlPath << '\n';
        }
        if (hasCTC && failed(goldengate::mapCTCBridgeControl(circuit, ctrlAddressBits, 12, error)))
          return fail("CTC control transport: " + error);
        if (failed(goldengate::attachCPUStreamControl(circuit,
                circuit.getName(), "GGNICCPUStreamControlWrapper",
                ctrlAddressBits, 12, error)))
          return fail("NIC CPU stream MCRFile transactions: " + error);
        if (failed(mlir::verify(*module)))
          return fail("NIC CPU stream MCRFile produced invalid FIRRTL IR");
        llvm::SmallString<256> nicCPUControlPath(outputDir), nicCPUControlAnnotations(outputDir);
        llvm::sys::path::append(nicCPUControlPath, "post-fame-nic-cpu-control.mlir");
        llvm::sys::path::append(nicCPUControlAnnotations, "post-fame-nic-cpu-control-all.json");
        std::error_code nicCPUControlError = emitDebugSnapshot(
            module->getOperation(), nicCPUControlPath, emitDebugSnapshots);
        if (nicCPUControlError)
          return fail("cannot write NIC CPU control transport: " + nicCPUControlError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, nicCPUControlAnnotations, error)))
          return fail("NIC CPU control transport annotations: " + error);
        llvm::outs() << "Mapped CIRCT NIC ordered CPU stream occupancy Nasti control in " << nicCPUControlPath << '\n';
      } else {
        if (failed(goldengate::mapCPUStreamControl(circuit, ctrlAddressBits, 12, error)))
          return fail("CPU stream MCRFile transactions: " + error);
        if (failed(mlir::verify(*module)))
          return fail("CPU stream MCRFile produced invalid FIRRTL IR");
        llvm::SmallString<256> cpuControlPath(outputDir), cpuControlAnnotations(outputDir);
        llvm::sys::path::append(cpuControlPath, "post-fame-cpu-stream-control.mlir");
        llvm::sys::path::append(cpuControlAnnotations, "post-fame-cpu-stream-control-all.json");
        std::error_code cpuControlError = emitDebugSnapshot(
            module->getOperation(), cpuControlPath, emitDebugSnapshots);
        if (cpuControlError)
          return fail("cannot write CPU stream MCRFile: " + cpuControlError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, cpuControlAnnotations, error)))
          return fail("CPU stream MCRFile annotations: " + error);
        llvm::outs() << "Mapped CIRCT CPU stream MCRFile transactions in " << cpuControlPath << '\n';
        if (failed(goldengate::addEmptyCPUStreamWrite(circuit, error)))
          return fail("empty CPU stream write boundary: " + error);
        if (failed(mlir::verify(*module)))
          return fail("empty CPU stream write produced invalid FIRRTL IR");
        llvm::SmallString<256> cpuWritePath(outputDir), cpuWriteAnnotations(outputDir);
        llvm::sys::path::append(cpuWritePath, "post-fame-cpu-stream-write.mlir");
        llvm::sys::path::append(cpuWriteAnnotations, "post-fame-cpu-stream-write-all.json");
        std::error_code cpuWriteError = emitDebugSnapshot(
            module->getOperation(), cpuWritePath, emitDebugSnapshots);
        if (cpuWriteError)
          return fail("cannot write empty CPU stream write boundary: " + cpuWriteError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, cpuWriteAnnotations, error)))
          return fail("empty CPU stream write annotations: " + error);
        llvm::outs() << "Mapped CIRCT empty CPU stream write boundary in " << cpuWritePath << '\n';
        if (failed(goldengate::addCPUStreamWriteBuffer(circuit, error)))
          return fail("CPU stream AW/W buffer: " + error);
        if (failed(mlir::verify(*module)))
          return fail("CPU stream AW/W buffer produced invalid FIRRTL IR");
        llvm::SmallString<256> cpuWriteBufferPath(outputDir), cpuWriteBufferAnnotations(outputDir);
        llvm::sys::path::append(cpuWriteBufferPath, "post-fame-cpu-stream-write-buffer.mlir");
        llvm::sys::path::append(cpuWriteBufferAnnotations, "post-fame-cpu-stream-write-buffer-all.json");
        std::error_code cpuWriteBufferError = emitDebugSnapshot(
            module->getOperation(), cpuWriteBufferPath, emitDebugSnapshots);
        if (cpuWriteBufferError)
          return fail("cannot write CPU stream AW/W buffer: " + cpuWriteBufferError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, cpuWriteBufferAnnotations, error)))
          return fail("CPU stream AW/W buffer annotations: " + error);
        llvm::outs() << "Buffered CIRCT CPU stream AW/W requests in " << cpuWriteBufferPath << '\n';
        if (failed(goldengate::addCPUStreamReadBuffer(circuit, error)))
          return fail("CPU stream AR buffer: " + error);
        if (failed(mlir::verify(*module)))
          return fail("CPU stream AR buffer produced invalid FIRRTL IR");
        llvm::SmallString<256> cpuReadBufferPath(outputDir), cpuReadBufferAnnotations(outputDir);
        llvm::sys::path::append(cpuReadBufferPath, "post-fame-cpu-stream-read-buffer.mlir");
        llvm::sys::path::append(cpuReadBufferAnnotations, "post-fame-cpu-stream-read-buffer-all.json");
        std::error_code cpuReadBufferError = emitDebugSnapshot(
            module->getOperation(), cpuReadBufferPath, emitDebugSnapshots);
        if (cpuReadBufferError)
          return fail("cannot write CPU stream AR buffer: " + cpuReadBufferError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, cpuReadBufferAnnotations, error)))
          return fail("CPU stream AR buffer annotations: " + error);
        llvm::outs() << "Buffered CIRCT CPU stream AR requests in " << cpuReadBufferPath << '\n';
        if (failed(goldengate::addCPUStreamResponseBuffer(circuit, error)))
          return fail("CPU stream R response buffer: " + error);
        if (failed(mlir::verify(*module)))
          return fail("CPU stream R response buffer produced invalid FIRRTL IR");
        llvm::SmallString<256> cpuResponseBufferPath(outputDir), cpuResponseBufferAnnotations(outputDir);
        llvm::sys::path::append(cpuResponseBufferPath, "post-fame-cpu-stream-response-buffer.mlir");
        llvm::sys::path::append(cpuResponseBufferAnnotations, "post-fame-cpu-stream-response-buffer-all.json");
        std::error_code cpuResponseBufferError = emitDebugSnapshot(
            module->getOperation(), cpuResponseBufferPath, emitDebugSnapshots);
        if (cpuResponseBufferError)
          return fail("cannot write CPU stream R response buffer: " + cpuResponseBufferError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, cpuResponseBufferAnnotations, error)))
          return fail("CPU stream R response buffer annotations: " + error);
        llvm::outs() << "Buffered CIRCT CPU stream R response beats in " << cpuResponseBufferPath << '\n';
        if (failed(goldengate::addCPUStreamWriteResponseBuffer(circuit, error)))
          return fail("CPU stream B response buffer: " + error);
        if (failed(mlir::verify(*module)))
          return fail("CPU stream B response buffer produced invalid FIRRTL IR");
        llvm::SmallString<256> cpuWriteResponseBufferPath(outputDir), cpuWriteResponseBufferAnnotations(outputDir);
        llvm::sys::path::append(cpuWriteResponseBufferPath, "post-fame-cpu-stream-write-response-buffer.mlir");
        llvm::sys::path::append(cpuWriteResponseBufferAnnotations, "post-fame-cpu-stream-write-response-buffer-all.json");
        std::error_code cpuWriteResponseBufferError = emitDebugSnapshot(
            module->getOperation(), cpuWriteResponseBufferPath, emitDebugSnapshots);
        if (cpuWriteResponseBufferError)
          return fail("cannot write CPU stream B response buffer: " + cpuWriteResponseBufferError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, cpuWriteResponseBufferAnnotations, error)))
          return fail("CPU stream B response buffer annotations: " + error);
        llvm::outs() << "Buffered CIRCT CPU stream B responses in " << cpuWriteResponseBufferPath << '\n';
      }
      }
      // With no streams, retain the PeekPoke control boundary for LoadMem.
      // No dummy stream, occupancy register or CPU driver is materialized.
      // Both CPU transport profiles now enter the same native LoadMem path.
      StringRef loadMemInput = !hasCPUStreams
              ? "GGPeekPokeBridgeControlWrapper" : cpuSinks.empty()
              ? "GGCPUStreamWriteResponseBufferWrapper" : "GGNICCPUStreamControlWrapper";
      if (hasGroundTest) {
        if (failed(goldengate::addGroundTestBridge(circuit, loadMemInput, error)) ||
            failed(goldengate::mapGroundTestBridgeControl(circuit, ctrlAddressBits, 12, error)))
          return fail("GroundTest bridge: " + error);
        if (failed(mlir::verify(*module)))
          return fail("GroundTest bridge produced invalid FIRRTL IR");
        loadMemInput = "GGGroundTestBridgeControlWrapper";
      }
      if (hasHostMemory) {
      if (failed(goldengate::attachLoadMemWriter(circuit, loadMemInput, error)))
        return fail("LoadMem writer: " + error);
      if (failed(mlir::verify(*module)))
        return fail("LoadMem writer produced invalid FIRRTL IR");
      llvm::SmallString<256> loadMemWriterPath(outputDir), loadMemWriterAnnotations(outputDir);
      llvm::sys::path::append(loadMemWriterPath, "post-fame-loadmem-writer.mlir");
      llvm::sys::path::append(loadMemWriterAnnotations, "post-fame-loadmem-writer-all.json");
      std::error_code loadMemWriterError = emitDebugSnapshot(
          module->getOperation(), loadMemWriterPath, emitDebugSnapshots);
      if (loadMemWriterError)
        return fail("cannot write LoadMem writer: " + loadMemWriterError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, loadMemWriterAnnotations, error)))
        return fail("LoadMem writer annotations: " + error);
      llvm::outs() << "Mapped CIRCT LoadMem writer bursts in " << loadMemWriterPath << '\n';
      if (failed(goldengate::addLoadMemRequests(circuit, error)))
        return fail("LoadMem requests: " + error);
      if (failed(mlir::verify(*module)))
        return fail("LoadMem requests produced invalid FIRRTL IR");
      llvm::SmallString<256> loadMemRequestsPath(outputDir), loadMemRequestsAnnotations(outputDir);
      llvm::sys::path::append(loadMemRequestsPath, "post-fame-loadmem-requests.mlir");
      llvm::sys::path::append(loadMemRequestsAnnotations, "post-fame-loadmem-requests-all.json");
      std::error_code loadMemRequestsError = emitDebugSnapshot(
          module->getOperation(), loadMemRequestsPath, emitDebugSnapshots);
      if (loadMemRequestsError)
        return fail("cannot write LoadMem requests: " + loadMemRequestsError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, loadMemRequestsAnnotations, error)))
        return fail("LoadMem requests annotations: " + error);
      llvm::outs() << "Queued CIRCT LoadMem writes and zero-fill requests in " << loadMemRequestsPath << '\n';
      if (failed(goldengate::addLoadMemWriteMMIO(circuit, error)))
        return fail("LoadMem write MMIO: " + error);
      if (failed(mlir::verify(*module)))
        return fail("LoadMem write MMIO produced invalid FIRRTL IR");
      llvm::SmallString<256> loadMemWriteMMIOPath(outputDir), loadMemWriteMMIOAnnotations(outputDir);
      llvm::sys::path::append(loadMemWriteMMIOPath, "post-fame-loadmem-write-mmio.mlir");
      llvm::sys::path::append(loadMemWriteMMIOAnnotations, "post-fame-loadmem-write-mmio-all.json");
      std::error_code loadMemWriteMMIOError = emitDebugSnapshot(
          module->getOperation(), loadMemWriteMMIOPath, emitDebugSnapshots);
      if (loadMemWriteMMIOError)
        return fail("cannot write LoadMem write MMIO: " + loadMemWriteMMIOError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, loadMemWriteMMIOAnnotations, error)))
        return fail("LoadMem write MMIO annotations: " + error);
      llvm::outs() << "Mapped CIRCT LoadMem write-address MMIO bank in " << loadMemWriteMMIOPath << '\n';
      if (failed(goldengate::addLoadMemWriteData(circuit, error)))
        return fail("LoadMem write data: " + error);
      if (failed(mlir::verify(*module)))
        return fail("LoadMem write data produced invalid FIRRTL IR");
      llvm::SmallString<256> loadMemWriteDataPath(outputDir), loadMemWriteDataAnnotations(outputDir);
      llvm::sys::path::append(loadMemWriteDataPath, "post-fame-loadmem-write-data.mlir");
      llvm::sys::path::append(loadMemWriteDataAnnotations, "post-fame-loadmem-write-data-all.json");
      std::error_code loadMemWriteDataError = emitDebugSnapshot(
          module->getOperation(), loadMemWriteDataPath, emitDebugSnapshots);
      if (loadMemWriteDataError)
        return fail("cannot write LoadMem write data: " + loadMemWriteDataError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, loadMemWriteDataAnnotations, error)))
        return fail("LoadMem write data annotations: " + error);
      llvm::outs() << "Mapped CIRCT LoadMem write-data FIFO in " << loadMemWriteDataPath << '\n';
      if (failed(goldengate::addLoadMemReadRequests(circuit, error)))
        return fail("LoadMem read requests: " + error);
      if (failed(mlir::verify(*module)))
        return fail("LoadMem read requests produced invalid FIRRTL IR");
      llvm::SmallString<256> loadMemReadRequestsPath(outputDir), loadMemReadRequestsAnnotations(outputDir);
      llvm::sys::path::append(loadMemReadRequestsPath, "post-fame-loadmem-read-requests.mlir");
      llvm::sys::path::append(loadMemReadRequestsAnnotations, "post-fame-loadmem-read-requests-all.json");
      std::error_code loadMemReadRequestsError = emitDebugSnapshot(
          module->getOperation(), loadMemReadRequestsPath, emitDebugSnapshots);
      if (loadMemReadRequestsError)
        return fail("cannot write LoadMem read requests: " + loadMemReadRequestsError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, loadMemReadRequestsAnnotations, error)))
        return fail("LoadMem read requests annotations: " + error);
      llvm::outs() << "Queued CIRCT LoadMem read-address requests in " << loadMemReadRequestsPath << '\n';
      if (failed(goldengate::addLoadMemReadData(circuit, error)))
        return fail("LoadMem read data: " + error);
      if (failed(mlir::verify(*module)))
        return fail("LoadMem read data produced invalid FIRRTL IR");
      llvm::SmallString<256> loadMemReadDataPath(outputDir), loadMemReadDataAnnotations(outputDir);
      llvm::sys::path::append(loadMemReadDataPath, "post-fame-loadmem-read-data.mlir");
      llvm::sys::path::append(loadMemReadDataAnnotations, "post-fame-loadmem-read-data-all.json");
      std::error_code loadMemReadDataError = emitDebugSnapshot(
          module->getOperation(), loadMemReadDataPath, emitDebugSnapshots);
      if (loadMemReadDataError)
        return fail("cannot write LoadMem read data: " + loadMemReadDataError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, loadMemReadDataAnnotations, error)))
        return fail("LoadMem read data annotations: " + error);
      llvm::outs() << "Mapped CIRCT LoadMem read-data FIFO in " << loadMemReadDataPath << '\n';
      if (failed(goldengate::mapLoadMemControl(circuit, ctrlAddressBits, 12, error)))
        return fail("LoadMem control: " + error);
      if (failed(mlir::verify(*module)))
        return fail("LoadMem control produced invalid FIRRTL IR");
      llvm::SmallString<256> loadMemControlPath(outputDir), loadMemControlAnnotations(outputDir);
      llvm::sys::path::append(loadMemControlPath, "post-fame-loadmem-control.mlir");
      llvm::sys::path::append(loadMemControlAnnotations, "post-fame-loadmem-control-all.json");
      std::error_code loadMemControlError = emitDebugSnapshot(
          module->getOperation(), loadMemControlPath, emitDebugSnapshots);
      if (loadMemControlError)
        return fail("cannot write LoadMem control: " + loadMemControlError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, loadMemControlAnnotations, error)))
        return fail("LoadMem control annotations: " + error);
      llvm::outs() << "Mapped CIRCT LoadMem MCRFile transactions in " << loadMemControlPath << '\n';
      }
      if (failed(goldengate::addControlErrorSlave(circuit, ctrlAddressBits, 12, circuit.getName(), error)))
        return fail("control error slave: " + error);
      if (failed(mlir::verify(*module)))
        return fail("control error slave produced invalid FIRRTL IR");
      llvm::SmallString<256> controlErrorPath(outputDir), controlErrorAnnotations(outputDir);
      llvm::sys::path::append(controlErrorPath, "post-fame-control-error-slave.mlir");
      llvm::sys::path::append(controlErrorAnnotations, "post-fame-control-error-slave-all.json");
      std::error_code controlErrorWriteError = emitDebugSnapshot(
          module->getOperation(), controlErrorPath, emitDebugSnapshots);
      if (controlErrorWriteError)
        return fail("cannot write control error slave: " + controlErrorWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, controlErrorAnnotations, error)))
        return fail("control error slave annotations: " + error);
      llvm::outs() << "Mapped CIRCT control decode-error endpoint in " << controlErrorPath << '\n';
      // Construct Master before allocation without changing the active top.
      // Its actual register bank, rather than a duplicated word count, defines
      // the descriptor; attachment to dispatch remains at its existing boundary.
      FModuleOp simulationMasterBank;
      if (failed(goldengate::materializeSimulationMasterBank(circuit, simulationMasterBank, error)))
        return fail("SimulationMaster materialization: " + error);
      if (failed(mlir::verify(*module)))
        return fail("SimulationMaster materialization produced invalid FIRRTL IR");
      llvm::SmallString<256> masterBankPath(outputDir), masterBankAnnotations(outputDir);
      llvm::sys::path::append(masterBankPath, "post-fame-simulation-master-bank.mlir");
      llvm::sys::path::append(masterBankAnnotations, "post-fame-simulation-master-bank-all.json");
      std::error_code masterBankWriteError = emitDebugSnapshot(
          module->getOperation(), masterBankPath, emitDebugSnapshots);
      if (masterBankWriteError)
        return fail("cannot write SimulationMaster materialization: " + masterBankWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, masterBankAnnotations, error)))
        return fail("SimulationMaster materialization annotations: " + error);
      llvm::outs() << "Materialized CIRCT SimulationMaster bank before control allocation in " << masterBankPath << '\n';
      // Materialize TSI independently of its late queue/scheduler attachment.
      // Allocation reads the actual nine-word bank and its register registry.
      SmallVector<FModuleOp> dmiHosts;
      if(hasDMI && failed(goldengate::materializeDMIBridgeHosts(circuit,ctrlAddressBits,12,dmiHosts,error)))
        return fail("DMI host materialization: "+error);
      FModuleOp tsiMMIOBank;
      if (hasTSI) {
      if (failed(goldengate::materializeTSIMMIOBank(circuit, tsiMMIOBank, error)))
        return fail("TSI MMIO materialization: " + error);
      if (failed(mlir::verify(*module)))
        return fail("TSI MMIO materialization produced invalid FIRRTL IR");
      llvm::SmallString<256> tsiBankPath(outputDir), tsiBankAnnotations(outputDir);
      llvm::sys::path::append(tsiBankPath, "post-fame-tsi-mmio-bank.mlir");
      llvm::sys::path::append(tsiBankAnnotations, "post-fame-tsi-mmio-bank-all.json");
      std::error_code tsiBankWriteError = emitDebugSnapshot(
          module->getOperation(), tsiBankPath, emitDebugSnapshots);
      if (tsiBankWriteError)
        return fail("cannot write TSI MMIO materialization: " + tsiBankWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, tsiBankAnnotations, error)))
        return fail("TSI MMIO materialization annotations: " + error);
      llvm::outs() << "Materialized CIRCT TSI MMIO bank before control allocation in " << tsiBankPath << '\n';
      }
      // Materialize BlockDev independently of its late queue/geometry/latency attachment.
      // Allocation reads the actual 26-word bank and its register registry.
      SmallVector<FModuleOp> blockDevMMIOBanks(blockDevCount);
      if (blockDevCount) {
      for (unsigned device = 0; device < blockDevCount; ++device)
        if (failed(goldengate::materializeBlockDevMMIOBank(
                circuit, blockDevMMIOBanks[device], error, device)))
          return fail("BlockDev MMIO materialization: " + error);
      if (failed(mlir::verify(*module)))
        return fail("BlockDev MMIO materialization produced invalid FIRRTL IR");
      llvm::SmallString<256> blockDevBankPath(outputDir), blockDevBankAnnotations(outputDir);
      llvm::sys::path::append(blockDevBankPath, "post-fame-blockdev-mmio-bank.mlir");
      llvm::sys::path::append(blockDevBankAnnotations, "post-fame-blockdev-mmio-bank-all.json");
      std::error_code blockDevBankWriteError = emitDebugSnapshot(
          module->getOperation(), blockDevBankPath, emitDebugSnapshots);
      if (blockDevBankWriteError)
        return fail("cannot write BlockDev MMIO materialization: " + blockDevBankWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, blockDevBankAnnotations, error)))
        return fail("BlockDev MMIO materialization annotations: " + error);
      llvm::outs() << "Materialized CIRCT BlockDev MMIO bank before control allocation in " << blockDevBankPath << '\n';
      }
      FModuleOp fasedFRFCFSBank, fasedLatencyBank, fasedRequestLimitsBank,
          fasedFunctionalModelBank, fasedResponseErrorsBank, fasedStatisticsBank,
          fasedHistogramsBank;
      if (hasHostMemory) {
      if (goldengate::getFASEDControlModelCount(circuit) > 1) {
        SmallVector<goldengate::FASEDControlBanks> banks;
        if (failed(goldengate::materializeFASEDControlBanks(circuit, banks, error)))
          return fail("per-model FASED control banks: " + error);
        if (failed(mlir::verify(*module)))
          return fail("per-model FASED control banks produced invalid FIRRTL IR");
        const auto &first = banks.front();
        fasedFRFCFSBank = first.dram; fasedLatencyBank = first.latency;
        fasedRequestLimitsBank = first.requestLimits; fasedFunctionalModelBank = first.functionalModel;
        fasedResponseErrorsBank = first.responseErrors; fasedStatisticsBank = first.statistics;
        fasedHistogramsBank = first.histograms;
        llvm::SmallString<256> path(outputDir), annotations(outputDir);
        llvm::sys::path::append(path, "post-fame-fased-control-banks.mlir");
        llvm::sys::path::append(annotations, "post-fame-fased-control-banks-all.json");
        if (auto ec = emitDebugSnapshot(module->getOperation(), path, emitDebugSnapshots))
          return fail("cannot write per-model FASED control banks: " + ec.message());
        if (failed(goldengate::emitAllAnnotations(circuit, annotations, error)))
          return fail("per-model FASED control bank annotations: " + error);
      } else if (fasedDRAM || fasedLatencyPipeLLC) {
        if (failed(goldengate::materializeFASEDFRFCFSMMIO(circuit, fasedFRFCFSBank, error)))
          return fail("FASED FRFCFS MMIO materialization: " + error);
        if (failed(mlir::verify(*module)))
          return fail("FASED FRFCFS MMIO materialization produced invalid FIRRTL IR");
        llvm::SmallString<256> bankPath(outputDir), bankAnnotations(outputDir);
        llvm::sys::path::append(bankPath, "post-fame-fased-frfcfs-mmio-bank.mlir");
        llvm::sys::path::append(bankAnnotations, "post-fame-fased-frfcfs-mmio-bank-all.json");
        if (auto ec = emitDebugSnapshot(module->getOperation(), bankPath, emitDebugSnapshots))
          return fail("cannot write FASED FRFCFS MMIO bank: " + ec.message());
        if (failed(goldengate::emitAllAnnotations(circuit, bankAnnotations, error)))
          return fail("FASED FRFCFS MMIO bank annotations: " + error);
        llvm::outs()
            << "Materialized CIRCT FASED DDR3 bank before control allocation\n";
      } else {
        // FASED host register fragments: allocate their state independently
        // of the later timing-model wrappers. Remaining fragments still attach late.
        if (failed(goldengate::materializeFASEDLatencyRegisters(circuit, fasedLatencyBank, error)))
          return fail("FASED latency materialization: " + error);
        if (failed(mlir::verify(*module)))
          return fail("FASED latency materialization produced invalid FIRRTL IR");
        goldengate::ControlMMIOWidget fasedLatencyWidget;
        if (failed(goldengate::deriveControlMMIOWidget(circuit, "FASED latency fragment",
                fasedLatencyBank.getName(), {fasedLatencyBank.getName()}, fasedLatencyWidget,
                error, Direction::Out)))
          return fail("FASED latency register registry: " + error);
        llvm::SmallString<256> fasedLatencyBankPath(outputDir), fasedLatencyBankAnnotations(outputDir);
        llvm::sys::path::append(fasedLatencyBankPath, "post-fame-fased-latency-bank.mlir");
        llvm::sys::path::append(fasedLatencyBankAnnotations, "post-fame-fased-latency-bank-all.json");
        std::error_code fasedLatencyBankWriteError = emitDebugSnapshot(
            module->getOperation(), fasedLatencyBankPath, emitDebugSnapshots);
        if (fasedLatencyBankWriteError)
          return fail("cannot write FASED latency materialization: " + fasedLatencyBankWriteError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedLatencyBankAnnotations, error)))
          return fail("FASED latency materialization annotations: " + error);
        llvm::outs() << "Materialized CIRCT FASED latency bank before control allocation in " << fasedLatencyBankPath << '\n';
        // Preserve global words 2/3 in this fragment's registry. It is not a
        // standalone widget; validate its offsets against the complete FASED
        // registry and typed adapter after all fragments have been assembled.
        if (failed(goldengate::materializeFASEDRequestLimits(circuit, fasedRequestLimitsBank, error)))
          return fail("FASED request-limit materialization: " + error);
        if (failed(mlir::verify(*module)))
          return fail("FASED request-limit materialization produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedRequestLimitsBankPath(outputDir), fasedRequestLimitsBankAnnotations(outputDir);
        llvm::sys::path::append(fasedRequestLimitsBankPath, "post-fame-fased-request-limits-bank.mlir");
        llvm::sys::path::append(fasedRequestLimitsBankAnnotations, "post-fame-fased-request-limits-bank-all.json");
        std::error_code fasedRequestLimitsBankWriteError = emitDebugSnapshot(
            module->getOperation(), fasedRequestLimitsBankPath, emitDebugSnapshots);
        if (fasedRequestLimitsBankWriteError)
          return fail("cannot write FASED request-limit materialization: " + fasedRequestLimitsBankWriteError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedRequestLimitsBankAnnotations, error)))
          return fail("FASED request-limit materialization annotations: " + error);
        llvm::outs() << "Materialized CIRCT FASED request-limit bank before control allocation in " << fasedRequestLimitsBankPath << '\n';
        // This sparse fragment retains global word 18; validate it with the
        // complete FASED registry and typed adapter after fragment assembly.
        if (failed(goldengate::materializeFASEDFunctionalModelRegister(circuit, fasedFunctionalModelBank, error)))
          return fail("FASED functional-model materialization: " + error);
        if (failed(mlir::verify(*module)))
          return fail("FASED functional-model materialization produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedFunctionalModelBankPath(outputDir), fasedFunctionalModelBankAnnotations(outputDir);
        llvm::sys::path::append(fasedFunctionalModelBankPath, "post-fame-fased-functional-model-bank.mlir");
        llvm::sys::path::append(fasedFunctionalModelBankAnnotations, "post-fame-fased-functional-model-bank-all.json");
        std::error_code fasedFunctionalModelBankWriteError = emitDebugSnapshot(
            module->getOperation(), fasedFunctionalModelBankPath, emitDebugSnapshots);
        if (fasedFunctionalModelBankWriteError)
          return fail("cannot write FASED functional-model materialization: " + fasedFunctionalModelBankWriteError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedFunctionalModelBankAnnotations, error)))
          return fail("FASED functional-model materialization annotations: " + error);
        llvm::outs() << "Materialized CIRCT FASED functional-model bank before control allocation in " << fasedFunctionalModelBankPath << '\n';
        // This sparse fragment retains global words 19/20; validate it with the
        // complete FASED registry and typed adapter after fragment assembly.
        if (failed(goldengate::materializeFASEDResponseErrors(circuit, fasedResponseErrorsBank, error)))
          return fail("FASED response-error materialization: " + error);
        if (failed(mlir::verify(*module)))
          return fail("FASED response-error materialization produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedResponseErrorsBankPath(outputDir), fasedResponseErrorsBankAnnotations(outputDir);
        llvm::sys::path::append(fasedResponseErrorsBankPath, "post-fame-fased-response-errors-bank.mlir");
        llvm::sys::path::append(fasedResponseErrorsBankAnnotations, "post-fame-fased-response-errors-bank-all.json");
        std::error_code fasedResponseErrorsBankWriteError = emitDebugSnapshot(
            module->getOperation(), fasedResponseErrorsBankPath, emitDebugSnapshots);
        if (fasedResponseErrorsBankWriteError)
          return fail("cannot write FASED response-error materialization: " + fasedResponseErrorsBankWriteError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedResponseErrorsBankAnnotations, error)))
          return fail("FASED response-error materialization annotations: " + error);
        llvm::outs() << "Materialized CIRCT FASED response-error bank before control allocation in " << fasedResponseErrorsBankPath << '\n';
        // This sparse fragment retains global words 14-17; combine its registry
        // with the other FASED banks after the final fragment is materialized.
        if (failed(goldengate::materializeFASEDStatistics(circuit, fasedStatisticsBank, error)))
          return fail("FASED statistics materialization: " + error);
        if (failed(mlir::verify(*module)))
          return fail("FASED statistics materialization produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedStatisticsBankPath(outputDir), fasedStatisticsBankAnnotations(outputDir);
        llvm::sys::path::append(fasedStatisticsBankPath, "post-fame-fased-statistics-bank.mlir");
        llvm::sys::path::append(fasedStatisticsBankAnnotations, "post-fame-fased-statistics-bank-all.json");
        std::error_code fasedStatisticsBankWriteError = emitDebugSnapshot(
            module->getOperation(), fasedStatisticsBankPath, emitDebugSnapshots);
        if (fasedStatisticsBankWriteError)
          return fail("cannot write FASED statistics materialization: " + fasedStatisticsBankWriteError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedStatisticsBankAnnotations, error)))
          return fail("FASED statistics materialization annotations: " + error);
        llvm::outs() << "Materialized CIRCT FASED statistics bank before control allocation in " << fasedStatisticsBankPath << '\n';
        if (failed(goldengate::materializeFASEDHistograms(circuit, fasedHistogramsBank, error)))
          return fail("FASED histogram materialization: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED histogram materialization produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedHistogramsBankPath(outputDir), fasedHistogramsBankAnnotations(outputDir);
        llvm::sys::path::append(fasedHistogramsBankPath, "post-fame-fased-histograms-bank.mlir");
        llvm::sys::path::append(fasedHistogramsBankAnnotations, "post-fame-fased-histograms-bank-all.json");
        std::error_code fasedHistogramsBankError = emitDebugSnapshot(
            module->getOperation(), fasedHistogramsBankPath, emitDebugSnapshots);
        if (fasedHistogramsBankError) return fail("cannot write FASED histogram bank: " + fasedHistogramsBankError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedHistogramsBankAnnotations, error)))
          return fail("FASED histogram materialization annotations: " + error);
        llvm::outs() << "Materialized CIRCT FASED histogram bank before control allocation in " << fasedHistogramsBankPath << '\n';
      }
      }
      // HasWidgets registration order is independent of IR module order. All
      // FASED fragments now exist, so derive its size from their complete
      // registry. Validate the assembled typed MCR port again before binding.
      SmallVector<llvm::StringRef> fasedRegisterModules;
      if (fasedDRAM || fasedLatencyPipeLLC)
        fasedRegisterModules = {"GGFASEDFRFCFSMMIO"};
      else
        fasedRegisterModules = {"GGFASEDLatencyRegisters", "GGFASEDRequestLimits",
            "GGFASEDHistograms", "GGFASEDStatistics", "GGFASEDFunctionalModelRegister", "GGFASEDResponseErrors"};
      SmallVector<goldengate::ControlMMIOWidget> controlWidgets;
      SmallVector<goldengate::ControlMMIORegion> controlRegions;
      if (failed(goldengate::allocateRocketControlMMIORegions(circuit, ctrlAddressBits, productionPrintHosts,
              controlWidgets, controlRegions, error)))
        return fail("control address allocation: " + error);
      if (failed(goldengate::addControlAddressDecode(circuit, ctrlAddressBits, controlRegions, error)))
        return fail("control address decoder: " + error);
      if (failed(mlir::verify(*module)))
        return fail("control address decoder produced invalid FIRRTL IR");
      llvm::SmallString<256> controlDecodePath(outputDir), controlDecodeAnnotations(outputDir);
      llvm::sys::path::append(controlDecodePath, "post-fame-control-address-decode.mlir");
      llvm::sys::path::append(controlDecodeAnnotations, "post-fame-control-address-decode-all.json");
      std::error_code controlDecodeWriteError = emitDebugSnapshot(
          module->getOperation(), controlDecodePath, emitDebugSnapshots);
      if (controlDecodeWriteError)
        return fail("cannot write control address decoder: " + controlDecodeWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, controlDecodeAnnotations, error)))
        return fail("control decoder annotations: " + error);
      llvm::outs() << "Mapped CIRCT control address decoder in " << controlDecodePath << '\n';
      // Both simplex and duplex CPU stream catalogs use the same decoded
      // region count for the AW route queue and per-slave write dispatch.
      if (failed(goldengate::addControlWriteRoute(circuit, error)))
        return fail("control write route: " + error);
      if (failed(mlir::verify(*module)))
        return fail("control write route produced invalid FIRRTL IR");
      llvm::SmallString<256> controlRoutePath(outputDir), controlRouteAnnotations(outputDir);
      llvm::sys::path::append(controlRoutePath, "post-fame-control-write-route.mlir");
      llvm::sys::path::append(controlRouteAnnotations, "post-fame-control-write-route-all.json");
      std::error_code controlRouteWriteError = emitDebugSnapshot(
          module->getOperation(), controlRoutePath, emitDebugSnapshots);
      if (controlRouteWriteError)
        return fail("cannot write control write route: " + controlRouteWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, controlRouteAnnotations, error)))
        return fail("control write route annotations: " + error);
      llvm::outs() << "Queued CIRCT control AW routes through accepted W.last in " << controlRoutePath << '\n';
      if (failed(goldengate::addControlWriteDispatch(circuit, error)))
        return fail("control write dispatch: " + error);
      if (failed(mlir::verify(*module)))
        return fail("control write dispatch produced invalid FIRRTL IR");
      llvm::SmallString<256> controlDispatchPath(outputDir), controlDispatchAnnotations(outputDir);
      llvm::sys::path::append(controlDispatchPath, "post-fame-control-write-dispatch.mlir");
      llvm::sys::path::append(controlDispatchAnnotations, "post-fame-control-write-dispatch-all.json");
      std::error_code controlDispatchWriteError = emitDebugSnapshot(
          module->getOperation(), controlDispatchPath, emitDebugSnapshots);
      if (controlDispatchWriteError)
        return fail("cannot write control write dispatch: " + controlDispatchWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, controlDispatchAnnotations, error)))
        return fail("control dispatch annotations: " + error);
      llvm::outs() << "Dispatched CIRCT control AW/W requests and connected the error endpoint in " << controlDispatchPath << '\n';
      if (failed(goldengate::bindRocketControlWidgetWrites(circuit, error)))
        return fail("control widget writes: " + error);
      if (failed(mlir::verify(*module)))
        return fail("control widget writes produced invalid FIRRTL IR");
      llvm::SmallString<256> widgetWritesPath(outputDir), widgetWritesAnnotations(outputDir);
      llvm::sys::path::append(widgetWritesPath, "post-fame-control-widget-writes.mlir");
      llvm::sys::path::append(widgetWritesAnnotations, "post-fame-control-widget-writes-all.json");
      std::error_code widgetWritesWriteError = emitDebugSnapshot(
          module->getOperation(), widgetWritesPath, emitDebugSnapshots);
      if (widgetWritesWriteError)
        return fail("cannot write control widget writes: " + widgetWritesWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, widgetWritesAnnotations, error)))
        return fail("control widget write annotations: " + error);
      llvm::outs() << "Bound CIRCT control AW/W requests to allocated widgets in " << widgetWritesPath << '\n';
      // Carry the complete allocated bank catalog into AR dispatch and B/R
      // collection. TracerV constructors have independent response lanes;
      // neither the bank count nor its slave index is fixed to bank zero.
      if (failed(goldengate::addControlReadDispatch(circuit, error)))
        return fail("control read dispatch: " + error);
      if (failed(mlir::verify(*module)))
        return fail("control read dispatch produced invalid FIRRTL IR");
      llvm::SmallString<256> controlReadsPath(outputDir), controlReadsAnnotations(outputDir);
      llvm::sys::path::append(controlReadsPath, "post-fame-control-read-dispatch.mlir");
      llvm::sys::path::append(controlReadsAnnotations, "post-fame-control-read-dispatch-all.json");
      std::error_code controlReadsWriteError = emitDebugSnapshot(
          module->getOperation(), controlReadsPath, emitDebugSnapshots);
      if (controlReadsWriteError)
        return fail("cannot write control read dispatch: " + controlReadsWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, controlReadsAnnotations, error)))
        return fail("control read annotations: " + error);
      llvm::outs() << "Dispatched CIRCT control AR requests to allocated widgets and the error endpoint in " << controlReadsPath << '\n';
      if (failed(goldengate::addControlReadTracker(circuit, error)))
        return fail("control read tracker: " + error);
      if (failed(mlir::verify(*module)))
        return fail("control read tracker produced invalid FIRRTL IR");
      llvm::SmallString<256> readTrackerPath(outputDir), readTrackerAnnotations(outputDir);
      llvm::sys::path::append(readTrackerPath, "post-fame-control-read-tracker.mlir");
      llvm::sys::path::append(readTrackerAnnotations, "post-fame-control-read-tracker-all.json");
      std::error_code readTrackerWriteError = emitDebugSnapshot(
          module->getOperation(), readTrackerPath, emitDebugSnapshots);
      if (readTrackerWriteError)
        return fail("cannot write control read tracker: " + readTrackerWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, readTrackerAnnotations, error)))
        return fail("control read tracker annotations: " + error);
      llvm::outs() << "Tracked CIRCT control AR transactions and accepted final R beats in " << readTrackerPath << '\n';
      if (failed(goldengate::addControlReadArbiter(circuit, error)))
        return fail("control read arbiter: " + error);
      if (failed(mlir::verify(*module)))
        return fail("control read arbiter produced invalid FIRRTL IR");
      llvm::SmallString<256> readArbiterPath(outputDir), readArbiterAnnotations(outputDir);
      llvm::sys::path::append(readArbiterPath, "post-fame-control-read-arbiter.mlir");
      llvm::sys::path::append(readArbiterAnnotations, "post-fame-control-read-arbiter-all.json");
      std::error_code readArbiterWriteError = emitDebugSnapshot(
          module->getOperation(), readArbiterPath, emitDebugSnapshots);
      if (readArbiterWriteError)
        return fail("cannot write control read arbiter: " + readArbiterWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, readArbiterAnnotations, error)))
        return fail("control read arbiter annotations: " + error);
      llvm::outs() << "Arbitrated CIRCT control R bursts and connected tracker retirement in " << readArbiterPath << '\n';
      if (failed(goldengate::addControlWriteArbiter(circuit, error)))
        return fail("control write arbiter: " + error);
      if (failed(mlir::verify(*module)))
        return fail("control write arbiter produced invalid FIRRTL IR");
      llvm::SmallString<256> writeArbiterPath(outputDir), writeArbiterAnnotations(outputDir);
      llvm::sys::path::append(writeArbiterPath, "post-fame-control-write-arbiter.mlir");
      llvm::sys::path::append(writeArbiterAnnotations, "post-fame-control-write-arbiter-all.json");
      std::error_code writeArbiterWriteError = emitDebugSnapshot(
          module->getOperation(), writeArbiterPath, emitDebugSnapshots);
      if (writeArbiterWriteError)
        return fail("cannot write control write arbiter: " + writeArbiterWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, writeArbiterAnnotations, error)))
        return fail("control write arbiter annotations: " + error);
      llvm::outs() << "Arbitrated CIRCT control B responses and exposed write retirement in " << writeArbiterPath << '\n';
      if (failed(goldengate::addControlWriteTracker(circuit, error)))
        return fail("control write tracker: " + error);
      if (failed(mlir::verify(*module)))
        return fail("control write tracker produced invalid FIRRTL IR");
      llvm::SmallString<256> writeTrackerPath(outputDir), writeTrackerAnnotations(outputDir);
      llvm::sys::path::append(writeTrackerPath, "post-fame-control-write-tracker.mlir");
      llvm::sys::path::append(writeTrackerAnnotations, "post-fame-control-write-tracker-all.json");
      std::error_code writeTrackerWriteError = emitDebugSnapshot(
          module->getOperation(), writeTrackerPath, emitDebugSnapshots);
      if (writeTrackerWriteError)
        return fail("cannot write control write tracker: " + writeTrackerWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, writeTrackerAnnotations, error)))
        return fail("control write tracker annotations: " + error);
      llvm::outs() << "Tracked CIRCT control AW transactions and accepted B responses in " << writeTrackerPath << '\n';
      if (failed(goldengate::attachSimulationMasterBank(circuit, simulationMasterBank, error)))
        return fail("SimulationMaster bank: " + error);
      if (failed(mlir::verify(*module)))
        return fail("SimulationMaster bank produced invalid FIRRTL IR");
      llvm::SmallString<256> masterPath(outputDir), masterAnnotations(outputDir);
      llvm::sys::path::append(masterPath, "post-fame-simulation-master.mlir");
      llvm::sys::path::append(masterAnnotations, "post-fame-simulation-master-all.json");
      std::error_code masterWriteError = emitDebugSnapshot(
          module->getOperation(), masterPath, emitDebugSnapshots);
      if (masterWriteError)
        return fail("cannot write SimulationMaster bank: " + masterWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, masterAnnotations, error)))
        return fail("SimulationMaster bank annotations: " + error);
      llvm::outs() << "Mapped CIRCT SimulationMaster initialization and presence registers in " << masterPath << '\n';
      if (failed(goldengate::mapSimulationMasterControl(circuit, ctrlAddressBits, 12, error)))
        return fail("SimulationMaster MCRFile: " + error);
      goldengate::ControlMMIOWidget mappedMaster;
      if (failed(goldengate::deriveControlMMIOWidget(circuit, "SimulationMaster_0",
              "GGSimulationMasterMCRFile", {simulationMasterBank.getName()}, mappedMaster, error)))
        return fail("SimulationMaster adapter register registry: " + error);
      auto masterWidget = llvm::find_if(controlWidgets, [](const auto &widget) {
        return widget.name == "SimulationMaster_0";
      });
      if (masterWidget == controlWidgets.end() || mappedMaster.registerCount != masterWidget->registerCount)
        return fail("SimulationMaster adapter word count differs from its allocated register bank");
      if (failed(mlir::verify(*module)))
        return fail("SimulationMaster MCRFile produced invalid FIRRTL IR");
      llvm::SmallString<256> masterControlPath(outputDir), masterControlAnnotations(outputDir);
      llvm::sys::path::append(masterControlPath, "post-fame-simulation-master-control.mlir");
      llvm::sys::path::append(masterControlAnnotations, "post-fame-simulation-master-control-all.json");
      std::error_code masterControlError = emitDebugSnapshot(
          module->getOperation(), masterControlPath, emitDebugSnapshots);
      if (masterControlError) return fail("cannot write SimulationMaster MCRFile: " + masterControlError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, masterControlAnnotations, error)))
        return fail("SimulationMaster MCRFile annotations: " + error);
      llvm::outs() << "Mapped CIRCT SimulationMaster MCRFile transactions in " << masterControlPath << '\n';
      if (failed(goldengate::bindSimulationMasterControl(circuit, error)))
        return fail("SimulationMaster control binding: " + error);
      if (failed(mlir::verify(*module)))
        return fail("SimulationMaster control binding produced invalid FIRRTL IR");
      llvm::SmallString<256> masterBoundPath(outputDir), masterBoundAnnotations(outputDir);
      llvm::sys::path::append(masterBoundPath, "post-fame-simulation-master-bound.mlir");
      llvm::sys::path::append(masterBoundAnnotations, "post-fame-simulation-master-bound-all.json");
      std::error_code masterBoundError = emitDebugSnapshot(
          module->getOperation(), masterBoundPath, emitDebugSnapshots);
      if (masterBoundError) return fail("cannot write SimulationMaster binding: " + masterBoundError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, masterBoundAnnotations, error)))
        return fail("SimulationMaster binding annotations: " + error);
      llvm::outs() << "Bound CIRCT SimulationMaster requests and responses using the control decoder catalog in " << masterBoundPath << '\n';
      if (hasTSI) {
      if (failed(goldengate::addTSITokenEngine(circuit, error)))
        return fail("TSI token mapping: " + error);
      if (failed(mlir::verify(*module))) return fail("TSI token mapping produced invalid FIRRTL IR");
      llvm::SmallString<256> tsiPath(outputDir), tsiAnnotations(outputDir);
      llvm::sys::path::append(tsiPath, "post-fame-tsi-token.mlir");
      llvm::sys::path::append(tsiAnnotations, "post-fame-tsi-token-all.json");
      std::error_code tsiWriteError = emitDebugSnapshot(
          module->getOperation(), tsiPath, emitDebugSnapshots);
      if (tsiWriteError) return fail("cannot write TSI token mapping: " + tsiWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, tsiAnnotations, error)))
        return fail("TSI token mapping annotations: " + error);
      llvm::outs() << "Mapped CIRCT TSI cycle scheduling and queue token gates in " << tsiPath << '\n';
      if (failed(goldengate::addTSIWordQueues(circuit, error)))
        return fail("TSI word queues: " + error);
      if (failed(mlir::verify(*module))) return fail("TSI word queues produced invalid FIRRTL IR");
      llvm::SmallString<256> tsiQueuesPath(outputDir), tsiQueuesAnnotations(outputDir);
      llvm::sys::path::append(tsiQueuesPath, "post-fame-tsi-word-queues.mlir");
      llvm::sys::path::append(tsiQueuesAnnotations, "post-fame-tsi-word-queues-all.json");
      std::error_code tsiQueuesWriteError = emitDebugSnapshot(
          module->getOperation(), tsiQueuesPath, emitDebugSnapshots);
      if (tsiQueuesWriteError) return fail("cannot write TSI word queues: " + tsiQueuesWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, tsiQueuesAnnotations, error)))
        return fail("TSI word queue annotations: " + error);
      llvm::outs() << "Buffered CIRCT TSI words in two 16-entry queues in " << tsiQueuesPath << '\n';
      if (failed(goldengate::attachTSIMMIOBank(circuit, tsiMMIOBank, error)))
        return fail("TSI MMIO bank: " + error);
      if (failed(mlir::verify(*module))) return fail("TSI MMIO bank produced invalid FIRRTL IR");
      llvm::SmallString<256> tsiMMIOPath(outputDir), tsiMMIOAnnotations(outputDir);
      llvm::sys::path::append(tsiMMIOPath, "post-fame-tsi-mmio.mlir");
      llvm::sys::path::append(tsiMMIOAnnotations, "post-fame-tsi-mmio-all.json");
      std::error_code tsiMMIOWriteError = emitDebugSnapshot(
          module->getOperation(), tsiMMIOPath, emitDebugSnapshots);
      if (tsiMMIOWriteError) return fail("cannot write TSI MMIO bank: " + tsiMMIOWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, tsiMMIOAnnotations, error)))
        return fail("TSI MMIO bank annotations: " + error);
      llvm::outs() << "Mapped CIRCT TSI queue and scheduler MMIO registers in " << tsiMMIOPath << '\n';
      if (failed(goldengate::mapTSIBridgeControl(circuit, ctrlAddressBits, 12, error)))
        return fail("TSI MCRFile control: " + error);
      for(unsigned i=0;i<tsiCount;++i) {
        auto widgetName=StringAttr::get(&context,"TSIBridgeModule_"+std::to_string(i));
        auto adapter=goldengate::indexedTSIName("GGTSIMCRFile",i),bank=goldengate::indexedTSIName("GGTSIMMIOBank",i);
        goldengate::ControlMMIOWidget mappedTSI;
        if(failed(goldengate::deriveControlMMIOWidget(circuit,widgetName.getValue(),adapter,{bank},mappedTSI,error)))
          return fail("TSI adapter register registry: "+error);
        auto widget=llvm::find_if(controlWidgets,[&](const auto &w){return w.name==widgetName.getValue();});
        if(widget==controlWidgets.end() || mappedTSI.registerCount!=widget->registerCount)
          return fail("TSI adapter register registry differs from its control allocation");
      }
      if (failed(mlir::verify(*module))) return fail("TSI MCRFile control produced invalid FIRRTL IR");
      llvm::SmallString<256> tsiControlPath(outputDir), tsiControlAnnotations(outputDir);
      llvm::sys::path::append(tsiControlPath, "post-fame-tsi-control.mlir");
      llvm::sys::path::append(tsiControlAnnotations, "post-fame-tsi-control-all.json");
      std::error_code tsiControlWriteError = emitDebugSnapshot(
          module->getOperation(), tsiControlPath, emitDebugSnapshots);
      if (tsiControlWriteError) return fail("cannot write TSI MCRFile control: " + tsiControlWriteError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, tsiControlAnnotations, error)))
        return fail("TSI MCRFile control annotations: " + error);
      llvm::outs() << "Mapped CIRCT TSI MCRFile transactions in " << tsiControlPath << '\n';
      if (failed(goldengate::bindTSIBridgeControl(circuit, error)))
        return fail("TSI control binding: " + error);
      if (failed(mlir::verify(*module))) return fail("TSI control binding produced invalid FIRRTL IR");
      llvm::SmallString<256> tsiBoundPath(outputDir), tsiBoundAnnotations(outputDir);
      llvm::sys::path::append(tsiBoundPath, "post-fame-tsi-bound.mlir");
      llvm::sys::path::append(tsiBoundAnnotations, "post-fame-tsi-bound-all.json");
      std::error_code tsiBoundError = emitDebugSnapshot(
          module->getOperation(), tsiBoundPath, emitDebugSnapshots);
      if (tsiBoundError) return fail("cannot write TSI binding: " + tsiBoundError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, tsiBoundAnnotations, error)))
        return fail("TSI binding annotations: " + error);
      llvm::outs() << "Bound CIRCT TSI requests and responses to control slave 3 in " << tsiBoundPath << '\n';
      }
      // NIC and no-NIC catalogs share the one-tracker BlockDev constructor.
      // Build its queues, control slave and target-cycle scheduler in both.
      if(hasDMI) {
        if(failed(goldengate::attachDMIBridgeHosts(circuit,dmiHosts,error)))return fail("DMI channel binding: "+error);
        if(failed(goldengate::bindDMIBridgeControl(circuit,error)))return fail("DMI control binding: "+error);
        if(failed(mlir::verify(*module)))return fail("DMI binding produced invalid FIRRTL IR");
        llvm::outs()<<"Attached "<<dmiCount<<" CIRCT DMI bridge hosts and allocated control routes\n";
      }
      for (unsigned device = 0; device < blockDevCount; ++device) {
      auto blockDevMMIOBank = blockDevMMIOBanks[device];
      auto widgetName = "BlockDevBridgeModule_" + std::to_string(device);
      if (failed(goldengate::attachBlockDevTokenEngine(circuit, circuit.getName(), error, device)))
        return fail("BlockDev token engine: " + error);
      if (failed(mlir::verify(*module))) return fail("BlockDev token engine produced invalid FIRRTL IR");
      llvm::SmallString<256> blockDevPath(outputDir), blockDevAnnotations(outputDir);
      llvm::sys::path::append(blockDevPath, "post-fame-blockdev-token.mlir");
      llvm::sys::path::append(blockDevAnnotations, "post-fame-blockdev-token-all.json");
      std::error_code blockDevError = emitDebugSnapshot(
          module->getOperation(), blockDevPath, emitDebugSnapshots);
      if (blockDevError) return fail("cannot write BlockDev token engine: " + blockDevError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, blockDevAnnotations, error)))
        return fail("BlockDev token annotations: " + error);
      llvm::outs() << "Mapped CIRCT BlockDev token gates, target cycle counter and write-beat tracking in " << blockDevPath << '\n';
      if (failed(goldengate::addBlockDevRequestQueue(circuit, error)))
        return fail("BlockDev request queue: " + error);
      if (failed(mlir::verify(*module))) return fail("BlockDev request queue produced invalid FIRRTL IR");
      llvm::SmallString<256> blockDevQueuePath(outputDir), blockDevQueueAnnotations(outputDir);
      llvm::sys::path::append(blockDevQueuePath, "post-fame-blockdev-request-queue.mlir");
      llvm::sys::path::append(blockDevQueueAnnotations, "post-fame-blockdev-request-queue-all.json");
      std::error_code blockDevQueueError = emitDebugSnapshot(
          module->getOperation(), blockDevQueuePath, emitDebugSnapshots);
      if (blockDevQueueError) return fail("cannot write BlockDev request queue: " + blockDevQueueError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, blockDevQueueAnnotations, error)))
        return fail("BlockDev request queue annotations: " + error);
      llvm::outs() << "Buffered CIRCT BlockDev requests in a 10-entry queue in " << blockDevQueuePath << '\n';
      if (failed(goldengate::addBlockDevDataQueue(circuit, error)))
        return fail("BlockDev data queue: " + error);
      if (failed(mlir::verify(*module))) return fail("BlockDev data queue produced invalid FIRRTL IR");
      llvm::SmallString<256> blockDevDataPath(outputDir), blockDevDataAnnotations(outputDir);
      llvm::sys::path::append(blockDevDataPath, "post-fame-blockdev-data-queue.mlir");
      llvm::sys::path::append(blockDevDataAnnotations, "post-fame-blockdev-data-queue-all.json");
      std::error_code blockDevDataError = emitDebugSnapshot(
          module->getOperation(), blockDevDataPath, emitDebugSnapshots);
      if (blockDevDataError) return fail("cannot write BlockDev data queue: " + blockDevDataError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, blockDevDataAnnotations, error)))
        return fail("BlockDev data queue annotations: " + error);
      llvm::outs() << "Buffered CIRCT BlockDev data in a 32-entry queue in " << blockDevDataPath << '\n';
      if (failed(goldengate::addBlockDevReadResponseQueue(circuit, error)))
        return fail("BlockDev read-response queue: " + error);
      if (failed(mlir::verify(*module))) return fail("BlockDev read-response queue produced invalid FIRRTL IR");
      llvm::SmallString<256> blockDevReadResponsePath(outputDir), blockDevReadResponseAnnotations(outputDir);
      llvm::sys::path::append(blockDevReadResponsePath, "post-fame-blockdev-read-response-queue.mlir");
      llvm::sys::path::append(blockDevReadResponseAnnotations, "post-fame-blockdev-read-response-queue-all.json");
      std::error_code blockDevReadResponseError = emitDebugSnapshot(
          module->getOperation(), blockDevReadResponsePath, emitDebugSnapshots);
      if (blockDevReadResponseError) return fail("cannot write BlockDev read-response queue: " + blockDevReadResponseError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, blockDevReadResponseAnnotations, error)))
        return fail("BlockDev read-response queue annotations: " + error);
      llvm::outs() << "Buffered CIRCT BlockDev read responses in a 32-entry queue in " << blockDevReadResponsePath << '\n';
      if (failed(goldengate::addBlockDevWriteAckQueue(circuit, error)))
        return fail("BlockDev write-ack queue: " + error);
      if (failed(mlir::verify(*module))) return fail("BlockDev write-ack queue produced invalid FIRRTL IR");
      llvm::SmallString<256> blockDevWriteAckPath(outputDir), blockDevWriteAckAnnotations(outputDir);
      llvm::sys::path::append(blockDevWriteAckPath, "post-fame-blockdev-write-ack-queue.mlir");
      llvm::sys::path::append(blockDevWriteAckAnnotations, "post-fame-blockdev-write-ack-queue-all.json");
      std::error_code blockDevWriteAckError = emitDebugSnapshot(
          module->getOperation(), blockDevWriteAckPath, emitDebugSnapshots);
      if (blockDevWriteAckError) return fail("cannot write BlockDev write-ack queue: " + blockDevWriteAckError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, blockDevWriteAckAnnotations, error)))
        return fail("BlockDev write-ack queue annotations: " + error);
      llvm::outs() << "Buffered CIRCT BlockDev write acknowledgements in a 4-entry queue in " << blockDevWriteAckPath << '\n';
      if (failed(goldengate::attachBlockDevMMIOBank(circuit, blockDevMMIOBank, error)))
        return fail("BlockDev MMIO bank: " + error);
      if (failed(mlir::verify(*module))) return fail("BlockDev MMIO bank produced invalid FIRRTL IR");
      llvm::SmallString<256> blockDevMMIOPath(outputDir), blockDevMMIOAnnotations(outputDir);
      llvm::sys::path::append(blockDevMMIOPath, "post-fame-blockdev-mmio.mlir");
      llvm::sys::path::append(blockDevMMIOAnnotations, "post-fame-blockdev-mmio-all.json");
      std::error_code blockDevMMIOError = emitDebugSnapshot(
          module->getOperation(), blockDevMMIOPath, emitDebugSnapshots);
      if (blockDevMMIOError) return fail("cannot write BlockDev MMIO bank: " + blockDevMMIOError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, blockDevMMIOAnnotations, error)))
        return fail("BlockDev MMIO bank annotations: " + error);
      llvm::outs() << "Mapped CIRCT BlockDev 26-word MMIO bank in " << blockDevMMIOPath << '\n';
      if (failed(goldengate::mapBlockDevBridgeControl(circuit, ctrlAddressBits, 12, error, device)))
        return fail("BlockDev control transport: " + error);
      goldengate::ControlMMIOWidget mappedBlockDev;
      if (failed(goldengate::deriveControlMMIOWidget(circuit, widgetName,
              "GGBlockDevMCRFile", {blockDevMMIOBank.getName()}, mappedBlockDev, error)))
        return fail("BlockDev adapter register registry: " + error);
      auto blockDevWidget = llvm::find_if(controlWidgets, [&](const auto &widget) {
        return widget.name == widgetName;
      });
      if (blockDevWidget == controlWidgets.end() || mappedBlockDev.registerCount != blockDevWidget->registerCount)
        return fail("BlockDev adapter word count differs from its allocated register bank");
      if (failed(mlir::verify(*module))) return fail("BlockDev control transport produced invalid FIRRTL IR");
      llvm::SmallString<256> blockDevControlPath(outputDir), blockDevControlAnnotations(outputDir);
      llvm::sys::path::append(blockDevControlPath, "post-fame-blockdev-control.mlir");
      llvm::sys::path::append(blockDevControlAnnotations, "post-fame-blockdev-control-all.json");
      std::error_code blockDevControlError = emitDebugSnapshot(
          module->getOperation(), blockDevControlPath, emitDebugSnapshots);
      if (blockDevControlError) return fail("cannot write BlockDev control transport: " + blockDevControlError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, blockDevControlAnnotations, error)))
        return fail("BlockDev control transport annotations: " + error);
      llvm::outs() << "Mapped CIRCT BlockDev MCRFile transactions in " << blockDevControlPath << '\n';
      if (failed(goldengate::bindBlockDevBridgeControl(circuit, error, device)))
        return fail("BlockDev control binding: " + error);
      if (failed(mlir::verify(*module))) return fail("BlockDev control binding produced invalid FIRRTL IR");
      llvm::SmallString<256> blockDevBoundPath(outputDir), blockDevBoundAnnotations(outputDir);
      llvm::sys::path::append(blockDevBoundPath, "post-fame-blockdev-bound.mlir");
      llvm::sys::path::append(blockDevBoundAnnotations, "post-fame-blockdev-bound-all.json");
      std::error_code blockDevBoundError = emitDebugSnapshot(
          module->getOperation(), blockDevBoundPath, emitDebugSnapshots);
      if (blockDevBoundError) return fail("cannot write BlockDev control binding: " + blockDevBoundError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, blockDevBoundAnnotations, error)))
        return fail("BlockDev control binding annotations: " + error);
      llvm::outs() << "Bound CIRCT BlockDev device " << device
                   << " to its allocated control region in " << blockDevBoundPath << '\n';
      if (failed(goldengate::addBlockDevWriteLatency(circuit, error)))
        return fail("BlockDev write latency: " + error);
      if (failed(mlir::verify(*module))) return fail("BlockDev write latency produced invalid FIRRTL IR");
      llvm::SmallString<256> blockDevWriteLatencyPath(outputDir), blockDevWriteLatencyAnnotations(outputDir);
      llvm::sys::path::append(blockDevWriteLatencyPath, "post-fame-blockdev-write-latency.mlir");
      llvm::sys::path::append(blockDevWriteLatencyAnnotations, "post-fame-blockdev-write-latency-all.json");
      std::error_code blockDevWriteLatencyError = emitDebugSnapshot(
          module->getOperation(), blockDevWriteLatencyPath, emitDebugSnapshots);
      if (blockDevWriteLatencyError) return fail("cannot write BlockDev write latency: " + blockDevWriteLatencyError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, blockDevWriteLatencyAnnotations, error)))
        return fail("BlockDev write latency annotations: " + error);
      llvm::outs() << "Mapped CIRCT BlockDev one-entry write latency pipe in " << blockDevWriteLatencyPath << '\n';
      if (failed(goldengate::addBlockDevReadLatency(circuit, error)))
        return fail("BlockDev read latency: " + error);
      if (failed(mlir::verify(*module))) return fail("BlockDev read latency produced invalid FIRRTL IR");
      llvm::SmallString<256> blockDevReadLatencyPath(outputDir), blockDevReadLatencyAnnotations(outputDir);
      llvm::sys::path::append(blockDevReadLatencyPath, "post-fame-blockdev-read-latency.mlir");
      llvm::sys::path::append(blockDevReadLatencyAnnotations, "post-fame-blockdev-read-latency-all.json");
      std::error_code blockDevReadLatencyError = emitDebugSnapshot(
          module->getOperation(), blockDevReadLatencyPath, emitDebugSnapshots);
      if (blockDevReadLatencyError) return fail("cannot write BlockDev read latency: " + blockDevReadLatencyError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, blockDevReadLatencyAnnotations, error)))
        return fail("BlockDev read latency annotations: " + error);
      llvm::outs() << "Mapped CIRCT BlockDev one-entry read latency pipe in " << blockDevReadLatencyPath << '\n';
      if (failed(goldengate::addBlockDevResponseScheduler(circuit, error)))
        return fail("BlockDev response scheduler: " + error);
      if (failed(mlir::verify(*module))) return fail("BlockDev response scheduler produced invalid FIRRTL IR");
      llvm::SmallString<256> blockDevResponseSchedulerPath(outputDir), blockDevResponseSchedulerAnnotations(outputDir);
      llvm::sys::path::append(blockDevResponseSchedulerPath, "post-fame-blockdev-response-scheduler.mlir");
      llvm::sys::path::append(blockDevResponseSchedulerAnnotations, "post-fame-blockdev-response-scheduler-all.json");
      std::error_code blockDevResponseSchedulerError = emitDebugSnapshot(
          module->getOperation(), blockDevResponseSchedulerPath, emitDebugSnapshots);
      if (blockDevResponseSchedulerError) return fail("cannot write BlockDev response scheduler: " + blockDevResponseSchedulerError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, blockDevResponseSchedulerAnnotations, error)))
        return fail("BlockDev response scheduler annotations: " + error);
      llvm::outs() << "Mapped CIRCT BlockDev response scheduler in " << blockDevResponseSchedulerPath << '\n';
      if (failed(goldengate::isolateBlockDevInstance(circuit, device, blockDevCount, error)) ||
          failed(mlir::verify(*module)))
        return fail("BlockDev device isolation: " + error);
      }
      if (hasHostMemory) {
      if (failed(hasDMI?goldengate::attachFASEDTokenEngine(circuit,circuit.getName(),error):goldengate::addFASEDTokenEngine(circuit, error)))
        return fail("FASED token engine: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED token engine produced invalid FIRRTL IR");
      llvm::SmallString<256> fasedTokenPath(outputDir), fasedTokenAnnotations(outputDir);
      llvm::sys::path::append(fasedTokenPath, "post-fame-fased-token.mlir");
      llvm::sys::path::append(fasedTokenAnnotations, "post-fame-fased-token-all.json");
      std::error_code fasedTokenError = emitDebugSnapshot(
          module->getOperation(), fasedTokenPath, emitDebugSnapshots);
      if (fasedTokenError) return fail("cannot write FASED token engine: " + fasedTokenError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, fasedTokenAnnotations, error)))
        return fail("FASED token engine annotations: " + error);
      llvm::outs() << "Mapped CIRCT FASED token engine in " << fasedTokenPath << '\n';
      if (failed(goldengate::addFASEDHostOutstanding(circuit, error)))
        return fail("FASED host outstanding: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED host outstanding produced invalid FIRRTL IR");
      llvm::SmallString<256> fasedHostPath(outputDir), fasedHostAnnotations(outputDir);
      llvm::sys::path::append(fasedHostPath, "post-fame-fased-host-outstanding.mlir");
      llvm::sys::path::append(fasedHostAnnotations, "post-fame-fased-host-outstanding-all.json");
      std::error_code fasedHostError = emitDebugSnapshot(
          module->getOperation(), fasedHostPath, emitDebugSnapshots);
      if (fasedHostError) return fail("cannot write FASED host outstanding: " + fasedHostError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, fasedHostAnnotations, error)))
        return fail("FASED host outstanding annotations: " + error);
      llvm::outs() << "Mapped CIRCT FASED host outstanding counters in " << fasedHostPath << '\n';
      if (failed(goldengate::addFASEDIngressAWQueue(circuit, error)))
        return fail("FASED AW ingress queue: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED AW ingress produced invalid FIRRTL IR");
      llvm::SmallString<256> fasedAWPath(outputDir), fasedAWAnnotations(outputDir);
      llvm::sys::path::append(fasedAWPath, "post-fame-fased-ingress-aw.mlir");
      llvm::sys::path::append(fasedAWAnnotations, "post-fame-fased-ingress-aw-all.json");
      std::error_code fasedAWError = emitDebugSnapshot(
          module->getOperation(), fasedAWPath, emitDebugSnapshots);
      if (fasedAWError) return fail("cannot write FASED AW ingress: " + fasedAWError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, fasedAWAnnotations, error)))
        return fail("FASED AW ingress annotations: " + error);
      llvm::outs() << "Buffered CIRCT FASED AW requests in a constructor-sized ingress queue in " << fasedAWPath << '\n';
      if (failed(goldengate::addFASEDIngressWQueue(circuit, error)))
        return fail("FASED W ingress queue: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED W ingress produced invalid FIRRTL IR");
      llvm::SmallString<256> fasedWPath(outputDir), fasedWAnnotations(outputDir);
      llvm::sys::path::append(fasedWPath, "post-fame-fased-ingress-w.mlir");
      llvm::sys::path::append(fasedWAnnotations, "post-fame-fased-ingress-w-all.json");
      std::error_code fasedWError = emitDebugSnapshot(
          module->getOperation(), fasedWPath, emitDebugSnapshots);
      if (fasedWError) return fail("cannot write FASED W ingress: " + fasedWError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, fasedWAnnotations, error)))
        return fail("FASED W ingress annotations: " + error);
      llvm::outs() << "Buffered CIRCT FASED W beats in a 16-entry ingress queue in " << fasedWPath << '\n';
      if (failed(goldengate::addFASEDIngressARQueue(circuit, error)))
        return fail("FASED AR ingress queue: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED AR ingress produced invalid FIRRTL IR");
      llvm::SmallString<256> fasedARPath(outputDir), fasedARAnnotations(outputDir);
      llvm::sys::path::append(fasedARPath, "post-fame-fased-ingress-ar.mlir");
      llvm::sys::path::append(fasedARAnnotations, "post-fame-fased-ingress-ar-all.json");
      std::error_code fasedARError = emitDebugSnapshot(
          module->getOperation(), fasedARPath, emitDebugSnapshots);
      if (fasedARError) return fail("cannot write FASED AR ingress: " + fasedARError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, fasedARAnnotations, error)))
        return fail("FASED AR ingress annotations: " + error);
      llvm::outs() << "Buffered CIRCT FASED AR requests in a 4-entry ingress queue in " << fasedARPath << '\n';
      if (failed(goldengate::addFASEDIngressCredits(circuit, error)))
        return fail("FASED ingress credits: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED ingress credits produced invalid FIRRTL IR");
      llvm::SmallString<256> fasedCreditsPath(outputDir), fasedCreditsAnnotations(outputDir);
      llvm::sys::path::append(fasedCreditsPath, "post-fame-fased-ingress-credits.mlir");
      llvm::sys::path::append(fasedCreditsAnnotations, "post-fame-fased-ingress-credits-all.json");
      std::error_code fasedCreditsError = emitDebugSnapshot(
          module->getOperation(), fasedCreditsPath, emitDebugSnapshots);
      if (fasedCreditsError) return fail("cannot write FASED ingress credits: " + fasedCreditsError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, fasedCreditsAnnotations, error)))
        return fail("FASED ingress credit annotations: " + error);
      llvm::outs() << "Mapped CIRCT FASED ingress credits and completed-write detection in " << fasedCreditsPath << '\n';
      if (failed(goldengate::addFASEDIngressOrder(circuit, error)))
        return fail("FASED ingress order: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED ingress order produced invalid FIRRTL IR");
      llvm::SmallString<256> fasedOrderPath(outputDir), fasedOrderAnnotations(outputDir);
      llvm::sys::path::append(fasedOrderPath, "post-fame-fased-ingress-order.mlir");
      llvm::sys::path::append(fasedOrderAnnotations, "post-fame-fased-ingress-order-all.json");
      std::error_code fasedOrderError = emitDebugSnapshot(
          module->getOperation(), fasedOrderPath, emitDebugSnapshots);
      if (fasedOrderError) return fail("cannot write FASED ingress order: " + fasedOrderError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, fasedOrderAnnotations, error)))
        return fail("FASED ingress order annotations: " + error);
      llvm::outs() << "Queued CIRCT FASED transaction order in two constructor-sized banks in " << fasedOrderPath << '\n';
      if (failed(goldengate::addFASEDIngressIssue(circuit, error)))
        return fail("FASED ingress issue: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED ingress issue produced invalid FIRRTL IR");
      llvm::SmallString<256> fasedIssuePath(outputDir), fasedIssueAnnotations(outputDir);
      llvm::sys::path::append(fasedIssuePath, "post-fame-fased-ingress-issue.mlir");
      llvm::sys::path::append(fasedIssueAnnotations, "post-fame-fased-ingress-issue-all.json");
      std::error_code fasedIssueError = emitDebugSnapshot(
          module->getOperation(), fasedIssuePath, emitDebugSnapshots);
      if (fasedIssueError) return fail("cannot write FASED ingress issue: " + fasedIssueError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, fasedIssueAnnotations, error)))
        return fail("FASED ingress issue annotations: " + error);
      llvm::outs() << "Mapped CIRCT FASED host request issue and accepted order retirement in " << fasedIssuePath << '\n';
      if (failed(goldengate::addFASEDIngressDeadlock(circuit, error)))
        return fail("FASED ingress deadlock: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED ingress deadlock produced invalid FIRRTL IR");
      llvm::SmallString<256> fasedDeadlockPath(outputDir), fasedDeadlockAnnotations(outputDir);
      llvm::sys::path::append(fasedDeadlockPath, "post-fame-fased-ingress-deadlock.mlir");
      llvm::sys::path::append(fasedDeadlockAnnotations, "post-fame-fased-ingress-deadlock-all.json");
      std::error_code fasedDeadlockError = emitDebugSnapshot(
          module->getOperation(), fasedDeadlockPath, emitDebugSnapshots);
      if (fasedDeadlockError) return fail("cannot write FASED ingress deadlock: " + fasedDeadlockError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, fasedDeadlockAnnotations, error)))
        return fail("FASED ingress deadlock annotations: " + error);
      llvm::outs() << "Mapped CIRCT FASED ingress enqueue deadlock assertions in " << fasedDeadlockPath << '\n';
      if (failed(goldengate::addFASEDReadBuffer(circuit, error)))
        return fail("FASED read buffer: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED read buffer produced invalid FIRRTL IR");
      llvm::SmallString<256> fasedReadBufferPath(outputDir), fasedReadBufferAnnotations(outputDir);
      llvm::sys::path::append(fasedReadBufferPath, "post-fame-fased-read-buffer.mlir");
      llvm::sys::path::append(fasedReadBufferAnnotations, "post-fame-fased-read-buffer-all.json");
      std::error_code fasedReadBufferError = emitDebugSnapshot(
          module->getOperation(), fasedReadBufferPath, emitDebugSnapshots);
      if (fasedReadBufferError) return fail("cannot write FASED read buffer: " + fasedReadBufferError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, fasedReadBufferAnnotations, error)))
        return fail("FASED read buffer annotations: " + error);
      llvm::outs() << "Buffered CIRCT FASED read responses in sixteen 8-beat ID queues in " << fasedReadBufferPath << '\n';
      if (failed(goldengate::addFASEDReadScheduler(circuit, error)))
        return fail("FASED read scheduler: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED read scheduler produced invalid FIRRTL IR");
      llvm::SmallString<256> fasedReadSchedulerPath(outputDir), fasedReadSchedulerAnnotations(outputDir);
      llvm::sys::path::append(fasedReadSchedulerPath, "post-fame-fased-read-scheduler.mlir");
      llvm::sys::path::append(fasedReadSchedulerAnnotations, "post-fame-fased-read-scheduler-all.json");
      std::error_code fasedReadSchedulerError = emitDebugSnapshot(
          module->getOperation(), fasedReadSchedulerPath, emitDebugSnapshots);
      if (fasedReadSchedulerError) return fail("cannot write FASED read scheduler: " + fasedReadSchedulerError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, fasedReadSchedulerAnnotations, error)))
        return fail("FASED read scheduler annotations: " + error);
      llvm::outs() << "Mapped CIRCT FASED read request scheduling and buffer retirement in " << fasedReadSchedulerPath << '\n';
      // The recorded NIC constructor also shares the 16 one-bit WriteEgress
      // counters. Connect host B acceptance and target acknowledgment readiness
      // through the same native operations used by the no-NIC model.
      if (failed(goldengate::addFASEDWriteEgress(circuit, error)))
        return fail("FASED write egress: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED write egress produced invalid FIRRTL IR");
      llvm::SmallString<256> fasedWriteEgressPath(outputDir), fasedWriteEgressAnnotations(outputDir);
      llvm::sys::path::append(fasedWriteEgressPath, "post-fame-fased-write-egress.mlir");
      llvm::sys::path::append(fasedWriteEgressAnnotations, "post-fame-fased-write-egress-all.json");
      std::error_code fasedWriteEgressError = emitDebugSnapshot(
          module->getOperation(), fasedWriteEgressPath, emitDebugSnapshots);
      if (fasedWriteEgressError) return fail("cannot write FASED write egress: " + fasedWriteEgressError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, fasedWriteEgressAnnotations, error)))
        return fail("FASED write egress annotations: " + error);
      llvm::outs() << "Mapped CIRCT FASED per-ID write acknowledgements and token readiness in " << fasedWriteEgressPath << '\n';
      if (fasedDRAM || fasedLatencyPipeLLC) {
        if (failed(goldengate::addFASEDFRFCFSBridge(circuit, error)))
          return fail("FASED FRFCFS timing/functional attachment: " + error);
        if (failed(mlir::verify(*module)))
          return fail("FASED FRFCFS bridge produced invalid FIRRTL IR");
        if (failed(goldengate::attachFASEDFRFCFSMMIO(circuit, fasedFRFCFSBank, error)))
          return fail("FASED FRFCFS MMIO attachment: " + error);
        if (failed(mlir::verify(*module)))
          return fail("FASED FRFCFS MMIO attachment produced invalid FIRRTL IR");
        llvm::SmallString<256> modelPath(outputDir), modelAnnotations(outputDir);
        llvm::sys::path::append(modelPath, "post-fame-fased-frfcfs-mmio.mlir");
        llvm::sys::path::append(modelAnnotations, "post-fame-fased-frfcfs-mmio-all.json");
        if (auto ec = emitDebugSnapshot(module->getOperation(), modelPath, emitDebugSnapshots))
          return fail("cannot write FASED FRFCFS attachment: " + ec.message());
        if (failed(goldengate::emitAllAnnotations(circuit, modelAnnotations, error)))
          return fail("FASED FRFCFS attachment annotations: " + error);
        llvm::outs() << "Attached CIRCT FASED DDR3 model and profile-specific "
                        "MMIO bank\n";
      } else {
        // NIC and no-NIC models share AXI4Releaser's pipe occupancy queues.
        // Advance their native state and model reset only on a target token.
        if (failed(goldengate::addFASEDResponseReleaser(circuit, error)))
          return fail("FASED response releaser: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED response releaser produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedResponseReleaserPath(outputDir), fasedResponseReleaserAnnotations(outputDir);
        llvm::sys::path::append(fasedResponseReleaserPath, "post-fame-fased-response-releaser.mlir");
        llvm::sys::path::append(fasedResponseReleaserAnnotations, "post-fame-fased-response-releaser-all.json");
        std::error_code fasedResponseReleaserError = emitDebugSnapshot(
            module->getOperation(), fasedResponseReleaserPath, emitDebugSnapshots);
        if (fasedResponseReleaserError) return fail("cannot write FASED response releaser: " + fasedResponseReleaserError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedResponseReleaserAnnotations, error)))
          return fail("FASED response releaser annotations: " + error);
        llvm::outs() << "Mapped CIRCT FASED target response release and egress request binding in " << fasedResponseReleaserPath << '\n';
        // The NIC model shares the targetFire-qualified cycle counter and
        // runtime latency arithmetic with the no-NIC FASED model.
        if (failed(goldengate::addFASEDTimingCycle(circuit, error)))
          return fail("FASED timing cycle: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED timing cycle produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedTimingCyclePath(outputDir), fasedTimingCycleAnnotations(outputDir);
        llvm::sys::path::append(fasedTimingCyclePath, "post-fame-fased-timing-cycle.mlir");
        llvm::sys::path::append(fasedTimingCycleAnnotations, "post-fame-fased-timing-cycle-all.json");
        std::error_code fasedTimingCycleError = emitDebugSnapshot(
            module->getOperation(), fasedTimingCyclePath, emitDebugSnapshots);
        if (fasedTimingCycleError) return fail("cannot write FASED timing cycle: " + fasedTimingCycleError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedTimingCycleAnnotations, error)))
          return fail("FASED timing cycle annotations: " + error);
        llvm::outs() << "Mapped CIRCT FASED timing cycle and latency release-cycle arithmetic in " << fasedTimingCyclePath << '\n';
        if (failed(goldengate::addFASEDReadLatency(circuit, error)))
          return fail("FASED read latency: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED read latency produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedReadLatencyPath(outputDir), fasedReadLatencyAnnotations(outputDir);
        llvm::sys::path::append(fasedReadLatencyPath, "post-fame-fased-read-latency.mlir");
        llvm::sys::path::append(fasedReadLatencyAnnotations, "post-fame-fased-read-latency-all.json");
        std::error_code fasedReadLatencyError = emitDebugSnapshot(
            module->getOperation(), fasedReadLatencyPath, emitDebugSnapshots);
        if (fasedReadLatencyError) return fail("cannot write FASED read latency: " + fasedReadLatencyError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedReadLatencyAnnotations, error)))
          return fail("FASED read latency annotations: " + error);
        llvm::outs() << "Mapped CIRCT FASED constructor-sized read latency queues and completion retirement in " << fasedReadLatencyPath << '\n';
        if (failed(goldengate::addFASEDWriteLatency(circuit, error)))
          return fail("FASED write latency: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED write latency produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedWriteLatencyPath(outputDir), fasedWriteLatencyAnnotations(outputDir);
        llvm::sys::path::append(fasedWriteLatencyPath, "post-fame-fased-write-latency.mlir");
        llvm::sys::path::append(fasedWriteLatencyAnnotations, "post-fame-fased-write-latency-all.json");
        std::error_code fasedWriteLatencyError = emitDebugSnapshot(
            module->getOperation(), fasedWriteLatencyPath, emitDebugSnapshots);
        if (fasedWriteLatencyError) return fail("cannot write FASED write latency: " + fasedWriteLatencyError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedWriteLatencyAnnotations, error)))
          return fail("FASED write latency annotations: " + error);
        llvm::outs() << "Mapped CIRCT FASED constructor-sized write latency queues and completion boundary in " << fasedWriteLatencyPath << '\n';
        if (failed(goldengate::addFASEDTimingAWQueue(circuit, error)))
          return fail("FASED timing AW queue: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED timing AW queue produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedTimingAWQueuePath(outputDir), fasedTimingAWQueueAnnotations(outputDir);
        llvm::sys::path::append(fasedTimingAWQueuePath, "post-fame-fased-timing-aw-queue.mlir");
        llvm::sys::path::append(fasedTimingAWQueueAnnotations, "post-fame-fased-timing-aw-queue-all.json");
        std::error_code fasedTimingAWQueueError = emitDebugSnapshot(
            module->getOperation(), fasedTimingAWQueuePath, emitDebugSnapshots);
        if (fasedTimingAWQueueError) return fail("cannot write FASED timing AW queue: " + fasedTimingAWQueueError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedTimingAWQueueAnnotations, error)))
          return fail("FASED timing AW queue annotations: " + error);
        llvm::outs() << "Mapped CIRCT FASED constructor-sized timing AW metadata queues and completion ID binding in " << fasedTimingAWQueuePath << '\n';
        if (failed(goldengate::addFASEDWritePairing(circuit, error)))
          return fail("FASED write pairing: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED write pairing produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedWritePairingPath(outputDir), fasedWritePairingAnnotations(outputDir);
        llvm::sys::path::append(fasedWritePairingPath, "post-fame-fased-write-pairing.mlir");
        llvm::sys::path::append(fasedWritePairingAnnotations, "post-fame-fased-write-pairing-all.json");
        std::error_code fasedWritePairingError = emitDebugSnapshot(
            module->getOperation(), fasedWritePairingPath, emitDebugSnapshots);
        if (fasedWritePairingError) return fail("cannot write FASED write pairing: " + fasedWritePairingError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedWritePairingAnnotations, error)))
          return fail("FASED write pairing annotations: " + error);
        llvm::outs() << "Mapped CIRCT FASED pending AW/W counters and completion pairing in " << fasedWritePairingPath << '\n';
        if (failed(goldengate::bindFASEDWriteRetirement(circuit, error)))
          return fail("FASED write retirement: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED write retirement produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedWriteRetirementPath(outputDir), fasedWriteRetirementAnnotations(outputDir);
        llvm::sys::path::append(fasedWriteRetirementPath, "post-fame-fased-write-retirement.mlir");
        llvm::sys::path::append(fasedWriteRetirementAnnotations, "post-fame-fased-write-retirement-all.json");
        std::error_code fasedWriteRetirementError = emitDebugSnapshot(
            module->getOperation(), fasedWriteRetirementPath, emitDebugSnapshots);
        if (fasedWriteRetirementError) return fail("cannot write FASED write retirement: " + fasedWriteRetirementError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedWriteRetirementAnnotations, error)))
          return fail("FASED write retirement annotations: " + error);
        llvm::outs() << "Bound CIRCT FASED accepted target B responses to pending write counters in " << fasedWriteRetirementPath << '\n';
        if (failed(goldengate::bindFASEDWriteAdmission(circuit, error)))
          return fail("FASED write admission: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED write admission produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedWriteAdmissionPath(outputDir), fasedWriteAdmissionAnnotations(outputDir);
        llvm::sys::path::append(fasedWriteAdmissionPath, "post-fame-fased-write-admission.mlir");
        llvm::sys::path::append(fasedWriteAdmissionAnnotations, "post-fame-fased-write-admission-all.json");
        std::error_code fasedWriteAdmissionError = emitDebugSnapshot(
            module->getOperation(), fasedWriteAdmissionPath, emitDebugSnapshots);
        if (fasedWriteAdmissionError) return fail("cannot write FASED write admission: " + fasedWriteAdmissionError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedWriteAdmissionAnnotations, error)))
          return fail("FASED write admission annotations: " + error);
        llvm::outs() << "Bound CIRCT FASED target AW/W readiness to pending write counters in " << fasedWriteAdmissionPath << '\n';
        if (failed(goldengate::bindFASEDReadAdmission(circuit, error)))
          return fail("FASED read admission: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED read admission produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedReadAdmissionPath(outputDir), fasedReadAdmissionAnnotations(outputDir);
        llvm::sys::path::append(fasedReadAdmissionPath, "post-fame-fased-read-admission.mlir");
        llvm::sys::path::append(fasedReadAdmissionAnnotations, "post-fame-fased-read-admission-all.json");
        std::error_code fasedReadAdmissionError = emitDebugSnapshot(
            module->getOperation(), fasedReadAdmissionPath, emitDebugSnapshots);
        if (fasedReadAdmissionError) return fail("cannot write FASED read admission: " + fasedReadAdmissionError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedReadAdmissionAnnotations, error)))
          return fail("FASED read admission annotations: " + error);
        llvm::outs() << "Bound CIRCT FASED pending reads, final R retirement and AR admission in " << fasedReadAdmissionPath << '\n';
        // NIC now closes AR admission and retires accepted final R beats.
        if (failed(goldengate::attachFASEDRequestLimits(circuit, fasedRequestLimitsBank, error)))
          return fail("FASED request limits: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED request limits produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedRequestLimitsPath(outputDir), fasedRequestLimitsAnnotations(outputDir);
        llvm::sys::path::append(fasedRequestLimitsPath, "post-fame-fased-request-limits.mlir");
        llvm::sys::path::append(fasedRequestLimitsAnnotations, "post-fame-fased-request-limits-all.json");
        std::error_code fasedRequestLimitsError = emitDebugSnapshot(
            module->getOperation(), fasedRequestLimitsPath, emitDebugSnapshots);
        if (fasedRequestLimitsError) return fail("cannot write FASED request limits: " + fasedRequestLimitsError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedRequestLimitsAnnotations, error)))
          return fail("FASED request limits annotations: " + error);
        llvm::outs() << "Mapped CIRCT FASED host-clock request-limit registers and admission binding in " << fasedRequestLimitsPath << '\n';
        if (failed(goldengate::attachFASEDLatencyRegisters(circuit, fasedLatencyBank, error)))
          return fail("FASED latency registers: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED latency registers produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedLatencyRegistersPath(outputDir), fasedLatencyRegistersAnnotations(outputDir);
        llvm::sys::path::append(fasedLatencyRegistersPath, "post-fame-fased-latency-registers.mlir");
        llvm::sys::path::append(fasedLatencyRegistersAnnotations, "post-fame-fased-latency-registers-all.json");
        std::error_code fasedLatencyRegistersError = emitDebugSnapshot(
            module->getOperation(), fasedLatencyRegistersPath, emitDebugSnapshots);
        if (fasedLatencyRegistersError) return fail("cannot write FASED latency registers: " + fasedLatencyRegistersError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedLatencyRegistersAnnotations, error)))
          return fail("FASED latency registers annotations: " + error);
        llvm::outs() << "Mapped CIRCT FASED host-clock latency registers and timing binding in " << fasedLatencyRegistersPath << '\n';
        if (failed(goldengate::attachFASEDFunctionalModelRegister(circuit, fasedFunctionalModelBank, error)))
          return fail("FASED functional model register: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED functional model register produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedFunctionalModelRegisterPath(outputDir), fasedFunctionalModelRegisterAnnotations(outputDir);
        llvm::sys::path::append(fasedFunctionalModelRegisterPath, "post-fame-fased-functional-model-register.mlir");
        llvm::sys::path::append(fasedFunctionalModelRegisterAnnotations, "post-fame-fased-functional-model-register-all.json");
        std::error_code fasedFunctionalModelRegisterError = emitDebugSnapshot(
            module->getOperation(), fasedFunctionalModelRegisterPath, emitDebugSnapshots);
        if (fasedFunctionalModelRegisterError) return fail("cannot write FASED functional model register: " + fasedFunctionalModelRegisterError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedFunctionalModelRegisterAnnotations, error)))
          return fail("FASED functional model register annotations: " + error);
        llvm::outs() << "Mapped CIRCT FASED host-clock functional model register and ingress binding in " << fasedFunctionalModelRegisterPath << '\n';
        if (failed(goldengate::attachFASEDResponseErrors(circuit, fasedResponseErrorsBank, error)))
          return fail("FASED response error registers: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED response error registers produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedResponseErrorsPath(outputDir), fasedResponseErrorsAnnotations(outputDir);
        llvm::sys::path::append(fasedResponseErrorsPath, "post-fame-fased-response-errors.mlir");
        llvm::sys::path::append(fasedResponseErrorsAnnotations, "post-fame-fased-response-errors-all.json");
        std::error_code fasedResponseErrorsError = emitDebugSnapshot(
            module->getOperation(), fasedResponseErrorsPath, emitDebugSnapshots);
        if (fasedResponseErrorsError) return fail("cannot write FASED response error registers: " + fasedResponseErrorsError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedResponseErrorsAnnotations, error)))
          return fail("FASED response error registers annotations: " + error);
        llvm::outs() << "Mapped CIRCT FASED host-clock response error registers and response handshake binding in " << fasedResponseErrorsPath << '\n';
        if (failed(goldengate::attachFASEDStatistics(circuit, fasedStatisticsBank, error)))
          return fail("FASED transaction and beat counters: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED transaction and beat counters produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedStatisticsPath(outputDir), fasedStatisticsAnnotations(outputDir);
        llvm::sys::path::append(fasedStatisticsPath, "post-fame-fased-statistics.mlir");
        llvm::sys::path::append(fasedStatisticsAnnotations, "post-fame-fased-statistics-all.json");
        std::error_code fasedStatisticsError = emitDebugSnapshot(
            module->getOperation(), fasedStatisticsPath, emitDebugSnapshots);
        if (fasedStatisticsError) return fail("cannot write FASED transaction and beat counters: " + fasedStatisticsError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedStatisticsAnnotations, error)))
          return fail("FASED transaction and beat counters annotations: " + error);
        llvm::outs() << "Mapped CIRCT FASED target-clock transaction and beat counters and read-only MMIO in " << fasedStatisticsPath << '\n';
        if (failed(goldengate::attachFASEDHistograms(circuit, fasedHistogramsBank, error)))
          return fail("FASED outstanding occupancy histograms: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED outstanding occupancy histograms produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedHistogramsPath(outputDir), fasedHistogramsAnnotations(outputDir);
        llvm::sys::path::append(fasedHistogramsPath, "post-fame-fased-histograms.mlir");
        llvm::sys::path::append(fasedHistogramsAnnotations, "post-fame-fased-histograms-all.json");
        std::error_code fasedHistogramsError = emitDebugSnapshot(
            module->getOperation(), fasedHistogramsPath, emitDebugSnapshots);
        if (fasedHistogramsError) return fail("cannot write FASED outstanding occupancy histograms: " + fasedHistogramsError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedHistogramsAnnotations, error)))
          return fail("FASED outstanding occupancy histograms annotations: " + error);
        llvm::outs() << "Mapped CIRCT FASED target-clock occupancy histograms and read-only MMIO in " << fasedHistogramsPath << '\n';
        // The same six decoded register fragments implement the recorded NIC
        // and no-NIC FASED profile. Assemble their lanes before control transport.
        if (failed(goldengate::addFASEDMMIOBank(circuit, error)))
          return fail("FASED MMIO bank: " + error);
        if (failed(mlir::verify(*module))) return fail("FASED MMIO bank produced invalid FIRRTL IR");
        llvm::SmallString<256> fasedMMIOPath(outputDir), fasedMMIOAnnotations(outputDir);
        llvm::sys::path::append(fasedMMIOPath, "post-fame-fased-mmio.mlir");
        llvm::sys::path::append(fasedMMIOAnnotations, "post-fame-fased-mmio-all.json");
        std::error_code fasedMMIOError = emitDebugSnapshot(
            module->getOperation(), fasedMMIOPath, emitDebugSnapshots);
        if (fasedMMIOError) return fail("cannot write FASED MMIO bank: " + fasedMMIOError.message());
        if (failed(goldengate::emitAllAnnotations(circuit, fasedMMIOAnnotations, error)))
          return fail("FASED MMIO bank annotations: " + error);
        llvm::outs() << "Assembled CIRCT FASED 21-word MMIO bank in " << fasedMMIOPath << '\n';
      }
      if (failed(goldengate::mapFASEDBridgeControl(circuit, ctrlAddressBits, 12, error)))
        return fail("FASED MCRFile control: " + error);
      for(unsigned index=0;index<goldengate::getFASEDControlModelCount(circuit);++index) {
        std::vector<std::string> storage;SmallVector<llvm::StringRef> fragments;
        for(auto name:fasedRegisterModules)storage.push_back(goldengate::indexedFASEDName(name,index));
        for(auto &name:storage)fragments.push_back(name);
        auto widgetName="FASEDMemoryTimingModel_"+std::to_string(index);
        goldengate::ControlMMIOWidget mappedFASED;
        if(failed(goldengate::deriveControlMMIOWidget(circuit,widgetName,
            goldengate::indexedFASEDName("GGFASEDMCRFile",index),fragments,mappedFASED,error)))
          return fail("FASED adapter register registry: "+error);
        auto allocated=llvm::find_if(controlWidgets,[&](const auto &widget){return widget.name==widgetName;});
        if(allocated==controlWidgets.end() || mappedFASED.registerCount!=allocated->registerCount)
          return fail("FASED adapter and fragment registry word count differs from allocated widget");
      }
      if (failed(mlir::verify(*module))) return fail("FASED MCRFile control produced invalid FIRRTL IR");
      llvm::SmallString<256> fasedControlPath(outputDir), fasedControlAnnotations(outputDir);
      llvm::sys::path::append(fasedControlPath, "post-fame-fased-control.mlir");
      llvm::sys::path::append(fasedControlAnnotations, "post-fame-fased-control-all.json");
      std::error_code fasedControlError = emitDebugSnapshot(
          module->getOperation(), fasedControlPath, emitDebugSnapshots);
      if (fasedControlError) return fail("cannot write FASED MCRFile control: " + fasedControlError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, fasedControlAnnotations, error)))
        return fail("FASED MCRFile control annotations: " + error);
      llvm::outs() << "Mapped CIRCT FASED MCRFile transactions in " << fasedControlPath << '\n';
      if (failed(goldengate::bindFASEDBridgeControl(circuit, error)))
        return fail("FASED control slave binding: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED control slave binding produced invalid FIRRTL IR");
      llvm::SmallString<256> fasedBoundPath(outputDir), fasedBoundAnnotations(outputDir);
      llvm::sys::path::append(fasedBoundPath, "post-fame-fased-bound.mlir");
      llvm::sys::path::append(fasedBoundAnnotations, "post-fame-fased-bound-all.json");
      std::error_code fasedBoundError = emitDebugSnapshot(
          module->getOperation(), fasedBoundPath, emitDebugSnapshots);
      if (fasedBoundError) return fail("cannot write FASED control binding: " + fasedBoundError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, fasedBoundAnnotations, error)))
        return fail("FASED control binding annotations: " + error);
      llvm::outs() << "Bound CIRCT FASED requests and responses to its catalog-selected control slave in " << fasedBoundPath << '\n';
      }
      // NIC and no-NIC share the full host-facing control ABI. Bind the
      // dispatcher requests and arbiter responses after all catalog slaves.
      if (failed(goldengate::bindControlMaster(circuit, circuit.getName(), error)))
        return fail("host control master binding: " + error);
      if (failed(mlir::verify(*module))) return fail("host control master binding produced invalid FIRRTL IR");
      llvm::SmallString<256> controlMasterPath(outputDir), controlMasterAnnotations(outputDir);
      llvm::sys::path::append(controlMasterPath, "post-fame-control-master.mlir");
      llvm::sys::path::append(controlMasterAnnotations, "post-fame-control-master-all.json");
      std::error_code controlMasterError = emitDebugSnapshot(
          module->getOperation(), controlMasterPath, emitDebugSnapshots);
      if (controlMasterError) return fail("cannot write host control master binding: " + controlMasterError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, controlMasterAnnotations, error)))
        return fail("host control master annotations: " + error);
      llvm::outs() << "Assembled CIRCT host control master in " << controlMasterPath << '\n';
      // NIC shares FASED's local 35/64/4-bit NASTI-to-AXI adaptation.
      // Keep its streaming ports while assembling the memory master.
      if (hasHostMemory) {
      if (failed(goldengate::bindFASEDHostMemory(circuit, error)))
        return fail("FASED host memory binding: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED host memory binding produced invalid FIRRTL IR");
      llvm::SmallString<256> hostMemoryPath(outputDir), hostMemoryAnnotations(outputDir);
      llvm::sys::path::append(hostMemoryPath, "post-fame-fased-host-memory.mlir");
      llvm::sys::path::append(hostMemoryAnnotations, "post-fame-fased-host-memory-all.json");
      std::error_code hostMemoryError = emitDebugSnapshot(
          module->getOperation(), hostMemoryPath, emitDebugSnapshots);
      if (hostMemoryError) return fail("cannot write FASED host memory binding: " + hostMemoryError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, hostMemoryAnnotations, error)))
        return fail("FASED host memory annotations: " + error);
      llvm::outs() << "Assembled CIRCT FASED host memory master in " << hostMemoryPath << '\n';
      if (failed(goldengate::addFASEDAddressTranslation(circuit, error)))
        return fail("FASED address translation: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED address translation produced invalid FIRRTL IR");
      llvm::SmallString<256> translationPath(outputDir), translationAnnotations(outputDir);
      llvm::sys::path::append(translationPath, "post-fame-fased-address-translation.mlir");
      llvm::sys::path::append(translationAnnotations, "post-fame-fased-address-translation-all.json");
      std::error_code translationError = emitDebugSnapshot(
          module->getOperation(), translationPath, emitDebugSnapshots);
      if (translationError) return fail("cannot write FASED address translation: " + translationError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, translationAnnotations, error)))
        return fail("FASED address translation annotations: " + error);
      llvm::outs() << "Translated CIRCT FASED addresses and host-clock bounds assertions in " << translationPath << '\n';
      if (failed(goldengate::addFASEDReadDeinterleaver(circuit, error)))
        return fail("FASED read deinterleaver: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED read deinterleaver produced invalid FIRRTL IR");
      llvm::SmallString<256> deinterleavePath(outputDir), deinterleaveAnnotations(outputDir);
      llvm::sys::path::append(deinterleavePath, "post-fame-fased-read-deinterleaver.mlir");
      llvm::sys::path::append(deinterleaveAnnotations, "post-fame-fased-read-deinterleaver-all.json");
      std::error_code deinterleaveError = emitDebugSnapshot(
          module->getOperation(), deinterleavePath, emitDebugSnapshots);
      if (deinterleaveError) return fail("cannot write FASED read deinterleaver: " + deinterleaveError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, deinterleaveAnnotations, error)))
        return fail("FASED read deinterleaver annotations: " + error);
      llvm::outs() << "Deinterleaved CIRCT FASED responses with sixteen eight-beat queues in " << deinterleavePath << '\n';
      if (failed(goldengate::addFASEDHostMemoryBuffer(circuit, error)))
        return fail("FASED host memory buffer: " + error);
      if (failed(mlir::verify(*module))) return fail("FASED host memory buffer produced invalid FIRRTL IR");
      llvm::SmallString<256> memoryBufferPath(outputDir), memoryBufferAnnotations(outputDir);
      llvm::sys::path::append(memoryBufferPath, "post-fame-fased-host-memory-buffer.mlir");
      llvm::sys::path::append(memoryBufferAnnotations, "post-fame-fased-host-memory-buffer-all.json");
      std::error_code memoryBufferError = emitDebugSnapshot(
          module->getOperation(), memoryBufferPath, emitDebugSnapshots);
      if (memoryBufferError) return fail("cannot write FASED host memory buffer: " + memoryBufferError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, memoryBufferAnnotations, error)))
        return fail("FASED host memory buffer annotations: " + error);
      llvm::outs() << "Buffered CIRCT FASED host memory with five two-entry queues in " << memoryBufferPath << '\n';
      unsigned hostModelCount;
      if(failed(goldengate::getFASEDModelCount(circuit,hostModelCount,error)))
        return fail("host memory source selection: "+error);
      bool multipleHostSources=hostModelCount>1||goldengate::getFASEDGeometry(circuit).idBits!=4||hostIDSpace.has_value();
      if(multipleHostSources||isVCU118||isF1) {
        goldengate::HostMemoryCrossbarOptions options;
        options.channels=connectedHostMemoryChannels;
        options.channelAddressBits=isF1?34:31;
        options.channelIDBits=isF1?16:6;
        options.fasedMaxFlightPerID=goldengate::getFASEDGeometry(circuit).idReuse;
        auto attached=multipleHostSources?goldengate::attachFASEDHostMemoryCrossbar(circuit,error):
          goldengate::attachHostMemoryCrossbar(circuit,options,error);
        if(failed(attached))return fail("host memory crossbar: "+error);
        if(failed(mlir::verify(*module)))return fail("multi-channel host memory crossbar produced invalid FIRRTL IR");
        llvm::SmallString<256> path(outputDir),annotations(outputDir);
        llvm::sys::path::append(path,"post-fame-host-memory-crossbar.mlir");
        llvm::sys::path::append(annotations,"post-fame-host-memory-crossbar-all.json");
        if(auto ec=emitDebugSnapshot(module->getOperation(),path,emitDebugSnapshots))
          return fail("cannot write host crossbar: "+ec.message());
        if(failed(goldengate::emitAllAnnotations(circuit,annotations,error)))
          return fail("host crossbar annotations: "+error);
        llvm::outs()<<"Attached CIRCT "<<(isF1?"F1":"VCU118")<<" host crossbar with "<<connectedHostMemoryChannels<<" connected channels in "<<path<<'\n';
      } else {
      if (failed(goldengate::addHostMemoryWriteArbiter(circuit, error)))
        return fail("host memory write arbiter: " + error);
      if (failed(mlir::verify(*module))) return fail("host memory write arbiter produced invalid FIRRTL IR");
      llvm::SmallString<256> hostMemoryWriteArbiterPath(outputDir), hostMemoryWriteArbiterAnnotations(outputDir);
      llvm::sys::path::append(hostMemoryWriteArbiterPath, "post-fame-host-memory-write-arbiter.mlir");
      llvm::sys::path::append(hostMemoryWriteArbiterAnnotations, "post-fame-host-memory-write-arbiter-all.json");
      std::error_code hostMemoryWriteArbiterError = emitDebugSnapshot(
          module->getOperation(), hostMemoryWriteArbiterPath, emitDebugSnapshots);
      if (hostMemoryWriteArbiterError) return fail("cannot write host memory write arbiter: " + hostMemoryWriteArbiterError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, hostMemoryWriteArbiterAnnotations, error)))
        return fail("host memory write arbiter annotations: " + error);
      llvm::outs() << "Arbitrated CIRCT LoadMem and FASED AW/W with a two-entry source queue in " << hostMemoryWriteArbiterPath << '\n';
      if (failed(goldengate::routeHostMemoryWriteResponses(circuit, error)))
        return fail("host memory write responses: " + error);
      if (failed(mlir::verify(*module))) return fail("host memory write responses produced invalid FIRRTL IR");
      llvm::SmallString<256> hostWriteResponsePath(outputDir), hostWriteResponseAnnotations(outputDir);
      llvm::sys::path::append(hostWriteResponsePath, "post-fame-host-memory-write-responses.mlir");
      llvm::sys::path::append(hostWriteResponseAnnotations, "post-fame-host-memory-write-responses-all.json");
      std::error_code hostWriteResponseError = emitDebugSnapshot(
          module->getOperation(), hostWriteResponsePath, emitDebugSnapshots);
      if (hostWriteResponseError) return fail("cannot write host memory write responses: " + hostWriteResponseError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, hostWriteResponseAnnotations, error)))
        return fail("host memory write response annotations: " + error);
      llvm::outs() << "Routed CIRCT host B responses to LoadMem ID 16 and FASED IDs 0..15 in " << hostWriteResponsePath << '\n';
      if (failed(goldengate::addHostMemoryReadArbiter(circuit, error)))
        return fail("host memory read arbiter: " + error);
      if (failed(mlir::verify(*module))) return fail("host memory read arbiter produced invalid FIRRTL IR");
      llvm::SmallString<256> hostReadArbiterPath(outputDir), hostReadArbiterAnnotations(outputDir);
      llvm::sys::path::append(hostReadArbiterPath, "post-fame-host-memory-read-arbiter.mlir");
      llvm::sys::path::append(hostReadArbiterAnnotations, "post-fame-host-memory-read-arbiter-all.json");
      std::error_code hostReadArbiterError = emitDebugSnapshot(
          module->getOperation(), hostReadArbiterPath, emitDebugSnapshots);
      if (hostReadArbiterError) return fail("cannot write host memory read arbiter: " + hostReadArbiterError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, hostReadArbiterAnnotations, error)))
        return fail("host memory read arbiter annotations: " + error);
      llvm::outs() << "Arbitrated CIRCT LoadMem and FASED AR requests in " << hostReadArbiterPath << '\n';
      if (failed(goldengate::routeHostMemoryReadResponses(circuit, error)))
        return fail("host memory read responses: " + error);
      if (failed(mlir::verify(*module))) return fail("host memory read responses produced invalid FIRRTL IR");
      llvm::SmallString<256> hostReadResponsePath(outputDir), hostReadResponseAnnotations(outputDir);
      llvm::sys::path::append(hostReadResponsePath, "post-fame-host-memory-read-responses.mlir");
      llvm::sys::path::append(hostReadResponseAnnotations, "post-fame-host-memory-read-responses-all.json");
      std::error_code hostReadResponseError = emitDebugSnapshot(
          module->getOperation(), hostReadResponsePath, emitDebugSnapshots);
      if (hostReadResponseError) return fail("cannot write host memory read responses: " + hostReadResponseError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, hostReadResponseAnnotations, error)))
        return fail("host memory read response annotations: " + error);
      llvm::outs() << "Routed CIRCT host R responses to LoadMem ID16 and FASED IDs0..15 in " << hostReadResponsePath << '\n';
      if (failed(goldengate::addHostMemoryOutputBuffer(circuit, error)))
        return fail("host memory output buffer: " + error);
      if (failed(mlir::verify(*module))) return fail("host memory output buffer produced invalid FIRRTL IR");
      llvm::SmallString<256> hostOutputBufferPath(outputDir), hostOutputBufferAnnotations(outputDir);
      llvm::sys::path::append(hostOutputBufferPath, "post-fame-host-memory-output-buffer.mlir");
      llvm::sys::path::append(hostOutputBufferAnnotations, "post-fame-host-memory-output-buffer-all.json");
      std::error_code hostOutputBufferError = emitDebugSnapshot(
          module->getOperation(), hostOutputBufferPath, emitDebugSnapshots);
      if (hostOutputBufferError) return fail("cannot write host memory output buffer: " + hostOutputBufferError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, hostOutputBufferAnnotations, error)))
        return fail("host memory output buffer annotations: " + error);
      llvm::outs() << "Buffered CIRCT host memory output with five two-entry queues in " << hostOutputBufferPath << '\n';
      if (failed(goldengate::specializeHostMemoryPort(circuit, error)))
        return fail("host memory platform port: " + error);
      if (failed(mlir::verify(*module))) return fail("host memory platform port produced invalid FIRRTL IR");
      llvm::SmallString<256> hostPlatformPath(outputDir), hostPlatformAnnotations(outputDir);
      llvm::sys::path::append(hostPlatformPath, "post-fame-host-memory-platform.mlir");
      llvm::sys::path::append(hostPlatformAnnotations, "post-fame-host-memory-platform-all.json");
      std::error_code hostPlatformError = emitDebugSnapshot(
          module->getOperation(), hostPlatformPath, emitDebugSnapshots);
      if (hostPlatformError) return fail("cannot write host memory platform port: " + hostPlatformError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, hostPlatformAnnotations, error)))
        return fail("host memory platform annotations: " + error);
      llvm::outs() << "Adapted CIRCT host memory to the sixteen-bit mem_0 ID interface in " << hostPlatformPath << '\n';
      }
      }
      if (hasCPUStreams && failed(goldengate::assembleCPUStreamPort(circuit, error)))
        return fail("CPU stream platform port: " + error);
      if (failed(mlir::verify(*module))) return fail("CPU stream platform port produced invalid FIRRTL IR");
      llvm::SmallString<256> cpuPlatformPath(outputDir), cpuPlatformAnnotations(outputDir);
      llvm::sys::path::append(cpuPlatformPath, "post-fame-cpu-stream-platform.mlir");
      llvm::sys::path::append(cpuPlatformAnnotations, "post-fame-cpu-stream-platform-all.json");
      std::error_code cpuPlatformError = emitDebugSnapshot(
          module->getOperation(), cpuPlatformPath, emitDebugSnapshots);
      if (cpuPlatformError) return fail("cannot write CPU stream platform port: " + cpuPlatformError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, cpuPlatformAnnotations, error)))
        return fail("CPU stream platform annotations: " + error);
      llvm::outs() << (hasCPUStreams ? "Assembled CIRCT CPU-managed AXI4 slave in "
                                     : "Omitted unused CIRCT CPU-managed AXI4 slave in ")
                   << cpuPlatformPath << '\n';
      if (isF2 && hasCPUStreams && failed(goldengate::enableF2CPUStreamWordReads(circuit, error)))
        return fail("F2 CPU-managed DWORD reads: " + error);
      if (failed(goldengate::assembleFPGATopShell(circuit, error, isF2, ctrlAddressBits)))
        return fail("FPGA top shell: " + error);
      if (failed(mlir::verify(*module))) return fail("FPGA top shell produced invalid FIRRTL IR");
      llvm::SmallString<256> fpgaTopPath(outputDir), fpgaTopAnnotations(outputDir);
      llvm::sys::path::append(fpgaTopPath, "post-fame-fpga-top.mlir");
      llvm::sys::path::append(fpgaTopAnnotations, "post-fame-fpga-top-all.json");
      std::error_code fpgaTopError = emitDebugSnapshot(
          module->getOperation(), fpgaTopPath, emitDebugSnapshots);
      if (fpgaTopError) return fail("cannot write FPGA top shell: " + fpgaTopError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, fpgaTopAnnotations, error)))
        return fail("FPGA top shell annotations: " + error);
      llvm::outs() << "Assembled CIRCT FPGATop clock/reset and "
                   << (hasCPUStreams ? "three" : "two") << " AXI4 interfaces in "
                   << fpgaTopPath << '\n';
      if (failed(goldengate::assembleF1Shim(circuit, error, isF2, preLinkPath,
                                          postLinkPath, ctrlAddressBits)))
        return fail("platform F1 shim: " + error);
      if (failed(mlir::verify(*module))) return fail("platform F1 shim produced invalid FIRRTL IR");
      // Scala SimulationMapping generates the platform header before AutoILA
      // appends internal probe/Clock export ports. Capture that same boundary;
      // the metasim interface describes physical ports, not debug routes.
      if (cpuSinks.empty() &&
          failed(goldengate::prepareMetasimInterfaceHeader(circuit, originalTargetName, error, isF2)))
        return fail("metasim interface header: " + error);
      llvm::SmallString<256> shimPath(outputDir), shimAnnotations(outputDir);
      llvm::sys::path::append(shimPath, "post-fame-f1-shim.mlir");
      llvm::sys::path::append(shimAnnotations, "post-fame-f1-shim-all.json");
      std::error_code shimError = emitDebugSnapshot(
          module->getOperation(), shimPath, emitDebugSnapshots);
      if (shimError) return fail("cannot write F1 shim: " + shimError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, shimAnnotations, error)))
        return fail("F1 shim annotations: " + error);
      llvm::outs() << "Assembled CIRCT " << platformConfig
                   << " F1Shim and accepted control request ID counters in " << shimPath << '\n';
      if (!cpuSinks.empty()) {
        // SimulationMapping derives interface constants from the physical
        // platform ports, independently of the NIC bridge constructors.
        // Keep this partial header in its own directory until the complete
        // driver header and RTL are available for publication together.
        if (failed(goldengate::prepareMetasimInterfaceHeader(
                circuit, originalTargetName, error, isF2)))
          return fail("NIC metasim interface header: " + error);
        llvm::SmallString<256> headerAnnotations(outputDir), headerDirectory(outputDir);
        llvm::sys::path::append(headerAnnotations, "post-fame-metasim-header-all.json");
        llvm::sys::path::append(headerDirectory, "metasim-interface");
        if (failed(goldengate::emitAllAnnotations(circuit, headerAnnotations, error)))
          return fail("NIC metasim interface annotations: " + error);
        if (auto ec = llvm::sys::fs::create_directories(headerDirectory))
          return fail("cannot create NIC metasim interface directory: " + ec.message());
        if (failed(goldengate::emitOutputFiles(
                circuit, headerDirectory, outputBase, error)))
          return fail("NIC metasim interface collateral: " + error);
        llvm::outs() << "Emitted CIRCT NIC metasim interface headers in "
                     << headerDirectory << '\n';
        auto interfaceAnnotations = circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations");
        if (failed(goldengate::prepareCPUManagedStreamHeader(circuit, error)))
          return fail("NIC CPU managed stream header: " + error);
        llvm::SmallString<256> streamAnnotations(outputDir), streamDirectory(outputDir);
        llvm::sys::path::append(streamAnnotations, "post-fame-cpu-stream-header-all.json");
        llvm::sys::path::append(streamDirectory, "cpu-stream-header");
        if (failed(goldengate::emitAllAnnotations(circuit, streamAnnotations, error)))
          return fail("NIC CPU stream header annotations: " + error);
        if (auto ec = llvm::sys::fs::create_directories(streamDirectory))
          return fail("cannot create NIC CPU stream header directory: " + ec.message());
        if (failed(goldengate::emitOutputFiles(circuit, streamDirectory, outputBase, error)))
          return fail("NIC CPU stream header collateral: " + error);
        llvm::outs() << "Emitted CIRCT incoming/outgoing CPU stream descriptors in " << streamDirectory << '\n';
        if (hasNIC && failed(goldengate::prepareNICHeader(circuit, error)))
          return fail("SimpleNIC driver header: " + error);
        llvm::SmallString<256> nicAnnotations(outputDir), nicDirectory(outputDir);
        llvm::sys::path::append(nicAnnotations, "post-fame-nic-header-all.json");
        llvm::sys::path::append(nicDirectory, "nic-header");
        if (failed(goldengate::emitAllAnnotations(circuit, nicAnnotations, error)))
          return fail("SimpleNIC driver header annotations: " + error);
        if (auto ec = llvm::sys::fs::create_directories(nicDirectory))
          return fail("cannot create SimpleNIC header directory: " + ec.message());
        if (failed(goldengate::emitOutputFiles(circuit, nicDirectory, outputBase, error)))
          return fail("SimpleNIC driver header collateral: " + error);
        llvm::outs() << "Emitted CIRCT SimpleNIC driver constructor in " << nicDirectory << '\n';
        if (failed(goldengate::prepareTracerVHeader(circuit, error)))
          return fail("NIC TracerV driver header: " + error);
        llvm::SmallString<256> traceAnnotations(outputDir), traceDirectory(outputDir);
        llvm::sys::path::append(traceAnnotations, "post-fame-tracerv-header-all.json");
        llvm::sys::path::append(traceDirectory, "tracerv-header");
        if (failed(goldengate::emitAllAnnotations(circuit, traceAnnotations, error)))
          return fail("NIC TracerV header annotations: " + error);
        if (auto ec = llvm::sys::fs::create_directories(traceDirectory))
          return fail("cannot create NIC TracerV header directory: " + ec.message());
        if (failed(goldengate::emitOutputFiles(circuit, traceDirectory, outputBase, error)))
          return fail("NIC TracerV driver header collateral: " + error);
        llvm::outs() << "Emitted CIRCT TracerV shared-stream constructor in " << traceDirectory << '\n';
        // Compose all widgets from the unextended physical interface header.
        // Each native emitter validates the same allocated CIRCT operations;
        // the composer publishes only after every widget succeeds on a clone.
        circuit->setAttr("rawAnnotations", interfaceAnnotations);
        if (failed(goldengate::prepareRocketDriverHeaders(circuit, error)))
          return fail("NIC complete driver headers: " + error);
        llvm::SmallString<256> driverAnnotations(outputDir), driverDirectory(outputDir);
        llvm::sys::path::append(driverAnnotations, "post-fame-driver-header-all.json");
        llvm::sys::path::append(driverDirectory, "driver-header");
        if (failed(goldengate::emitAllAnnotations(circuit, driverAnnotations, error)))
          return fail("NIC complete driver header annotations: " + error);
        if (auto ec = llvm::sys::fs::create_directories(driverDirectory))
          return fail("cannot create NIC complete driver header directory: " + ec.message());
        if (failed(goldengate::emitOutputFiles(circuit, driverDirectory, outputBase, error)))
          return fail("NIC complete driver header collateral: " + error);
        llvm::outs() << "Emitted CIRCT complete NIC driver header in " << driverDirectory << '\n';
        // The common host-clock, hierarchy and RTL pipeline prepares headers
        // after host specialization. Resume from the physical interface archive
        // so those native emitters see their original inputs, rather than the
        // already completed diagnostic header above.
        circuit->setAttr("rawAnnotations", interfaceAnnotations);
      }
      } // CPU-managed host, platform and diagnostic header assembly.
      auto prepareDriverHeaders = [&]() -> int {
        // The Vitis composition validates and publishes drivers before adding
        // its physical shim; the CPU path retains its established late gate.
        if (isVitis) return 0;
        if (failed(goldengate::prepareRocketDriverHeaders(circuit, error)))
          return fail("Rocket driver headers: " + error);
        return 0;
      };
      // MMIO header analysis uses the assembled aggregate banks. Capture its
      // result before debug payload lowering, then publish it at the existing
      // collateral boundary without changing annotation order.
      mlir::DictionaryAttr ilaDriverHeader, ilaPeerMap, ilaF2StreamProtocol;
      auto isDriverHeader = [](mlir::DictionaryAttr dict) {
        auto suffix = dict ? dict.getAs<mlir::StringAttr>("fileSuffix")
                           : mlir::StringAttr();
        auto cls = dict ? dict.getAs<mlir::StringAttr>("class")
                        : mlir::StringAttr();
        return suffix && cls && suffix.getValue() == ".const.h" &&
               cls.getValue() == goldengate::AnnotationClasses::OutputFile;
      };
      if (enableAutoILA) {
        auto original = circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations");
        if (int result = prepareDriverHeaders()) return result;
        for (auto attr : circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations")) {
          auto dict = mlir::dyn_cast<mlir::DictionaryAttr>(attr);
          if (isDriverHeader(dict))
            ilaDriverHeader = dict;
          if (dict && dict.getAs<mlir::StringAttr>("class") == goldengate::AnnotationClasses::OutputFile &&
              dict.getAs<mlir::StringAttr>("fileSuffix") == ".peer2peer.const.yaml")
            ilaPeerMap = dict;
          if (dict && dict.getAs<mlir::StringAttr>("class") == goldengate::AnnotationClasses::OutputFile &&
              dict.getAs<mlir::StringAttr>("fileSuffix") == ".f2-cpu-stream-protocol.json") {
            if (ilaF2StreamProtocol) return fail("duplicate F2 source-count ACK protocol capture");
            ilaF2StreamProtocol = dict;
          }
        }
        if (isF2 && hasCPUStreams && !ilaF2StreamProtocol)
          return fail("F2 source-count ACK protocol capture failed");
        if (!ilaDriverHeader || !ilaPeerMap)
          return fail("AutoILA driver header/peer map capture failed");
        circuit->setAttr("rawAnnotations", original);
      }
      if (enableAutoILA && failed(goldengate::prepareAutoILAAnnotations(
              circuit, false, fameDebugCircuit, error)))
        return fail("AutoILA circuit identity: " + error);
      // HostDecouplingRenames points debug selections at channel payload
      // fields. Lower those fields and retained targets together before the
      // ground-value TopWiring analysis.
      if (enableAutoILA && failed(goldengate::lowerTypesWithRetainedTargets(
              *module, circuit, error, goldengate::RetainedTargetScope::FpgaDebugOnly)))
        return fail("AutoILA payload LowerTypes: " + error);
      if (enableAutoILA && failed(emitAutoILAAnalysis(circuit, outputDir, error)))
        return fail("AutoILA analysis: " + error);
      unsigned ilaProbes = 0;
      if (failed(goldengate::runAutoILA(circuit, enableAutoILA, ilaOptions, ilaProbes, error)))
        return fail("AutoILA host wiring: " + error);
      if (failed(mlir::verify(*module)))
        return fail("AutoILA host wiring produced invalid FIRRTL IR");
      llvm::outs() << "Completed CIRCT AutoILA host wiring with " << ilaProbes << " probes\n";
      unsigned wiredHostClocks = 0;
      if (failed(goldengate::wireHostClock(circuit, wiredHostClocks, error)))
        return fail("host clock wiring: " + error);
      if (failed(mlir::verify(*module))) return fail("host clock wiring produced invalid FIRRTL IR");
      llvm::SmallString<256> hostClockPath(outputDir), hostClockAnnotations(outputDir);
      llvm::sys::path::append(hostClockPath, "post-host-clock-wiring.mlir");
      llvm::sys::path::append(hostClockAnnotations, "post-host-clock-wiring-all.json");
      std::error_code hostClockError = emitDebugSnapshot(
          module->getOperation(), hostClockPath, emitDebugSnapshots);
      if (hostClockError) return fail("cannot write host clock wiring: " + hostClockError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, hostClockAnnotations, error)))
        return fail("host clock wiring annotations: " + error);
      llvm::outs() << "Wired " << wiredHostClocks << " CIRCT host clock sinks in " << hostClockPath << '\n';
      if (failed(goldengate::specializeXilinxClockGates(circuit, error)))
        return fail("Xilinx host specialization: " + error);
      if (failed(mlir::verify(*module)))
        return fail("Xilinx host specialization produced invalid FIRRTL IR");
      llvm::SmallString<256> xilinxPath(outputDir), xilinxAnnotations(outputDir);
      llvm::sys::path::append(xilinxPath, "post-xilinx-host-specialization.mlir");
      llvm::sys::path::append(xilinxAnnotations, "post-xilinx-host-specialization-all.json");
      std::error_code xilinxError = emitDebugSnapshot(
          module->getOperation(), xilinxPath, emitDebugSnapshots);
      if (xilinxError)
        return fail("cannot write Xilinx host specialization: " + xilinxError.message());
      if (failed(goldengate::emitAllAnnotations(circuit, xilinxAnnotations, error)))
        return fail("Xilinx host specialization annotations: " + error);
      llvm::outs() << "Specialized CIRCT abstract clocks to Xilinx BUFGCE in " << xilinxPath << '\n';
      // Driver analyses consume the deliberately retained assembly boundaries.
      // Collapse those boundaries only once every header has been prepared;
      // XDC then resolves the final, shallow native CIRCT instance graph.
      if (!enableAutoILA)
        if (int result = prepareDriverHeaders()) return result;
      llvm::SmallString<256> normalizedRTLPath(outputDir);
      llvm::sys::path::append(normalizedRTLPath, outputBase + ".sv");
      unsigned inlinedHostWrappers = 0;
      if (failed(goldengate::normalizeHostHierarchy(
              *module, normalizedRTLPath, inlinedHostWrappers, error, firPath)))
        return fail("host hierarchy normalization: " + error);
      llvm::SmallString<256> normalizedHierarchyPath(outputDir);
      llvm::sys::path::append(normalizedHierarchyPath, "post-host-hierarchy-normalization.mlir");
      std::error_code hierarchyError = emitDebugSnapshot(
          module->getOperation(), normalizedHierarchyPath, emitDebugSnapshots);
      if (hierarchyError) return fail("cannot write normalized host hierarchy: " + hierarchyError.message());
      llvm::outs() << "Inlined " << inlinedHostWrappers
                   << " CIRCT host assembly wrappers in " << normalizedHierarchyPath << '\n';
      if (failed(goldengate::prepareXDCOutput(circuit, error)))
        return fail("XDC output preparation: " + error);
      if (enableAutoILA) {
        auto raw = circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations");
        llvm::SmallVector<mlir::Attribute> updated;
        for (auto attr : raw) {
          auto dict = mlir::dyn_cast<mlir::DictionaryAttr>(attr);
          if (isDriverHeader(dict))
            attr = ilaDriverHeader;
          updated.push_back(attr);
        }
        // CPU stream geometry was validated before payload lowering. Publish
        // its map with the captured header after restoring the same archive.
        if (!isVitis) updated.push_back(ilaPeerMap);
        if (ilaF2StreamProtocol) updated.push_back(ilaF2StreamProtocol);
        circuit->setAttr("rawAnnotations", mlir::ArrayAttr::get(&context, updated));
      }
      if (isF2) {
        unsigned protocols = 0;
        for (auto attr : circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations")) {
          auto dict = mlir::dyn_cast<mlir::DictionaryAttr>(attr);
          if (!dict || dict.getAs<mlir::StringAttr>("class") != goldengate::AnnotationClasses::OutputFile ||
              dict.getAs<mlir::StringAttr>("fileSuffix") != ".f2-cpu-stream-protocol.json") continue;
          auto body = dict.getAs<mlir::StringAttr>("body");
          if (!body || body.getValue().empty()) return fail("F2 source-count ACK protocol body missing");
          ++protocols;
        }
        if (protocols != 1) return fail("F2 source-count ACK protocol output inventory differs");
      }
      llvm::SmallString<256> xdcAnnotations(outputDir);
      llvm::sys::path::append(xdcAnnotations, "post-fame-xdc-all.json");
      if (failed(goldengate::emitAllAnnotations(circuit, xdcAnnotations, error)))
        return fail("XDC output annotations: " + error);
      if (failed(goldengate::emitOutputFiles(circuit, outputDir, outputBase, error)))
        return fail("Golden Gate output files: " + error);
      llvm::outs() << "Emitted CIRCT Golden Gate annotated collateral with base " << outputBase << '\n';
      llvm::SmallString<256> rtlPath(outputDir);
      llvm::sys::path::append(rtlPath, outputBase + ".sv");
      llvm::SmallString<256> memoryOriginsPath(outputDir);
      llvm::sys::path::append(memoryOriginsPath,
                             outputBase + ".memory-origins.json");
      if (failed(goldengate::emitSimulatorRTL(*module, firPath, rtlPath, error,
                                             memoryOriginsPath)))
        return fail("simulator RTL: " + error);
      llvm::outs() << "Emitted CIRCT simulator RTL in " << rtlPath << '\n';
    }
    return 0;
  }

  auto emitPrintStubBoundary = [&]() -> int {
    std::string error;
    llvm::SmallVector<goldengate::PrintStub> stubs;
    if (failed(goldengate::synthesizePrintStubs(circuit, stubs, error)))
      return fail("PrintSynthesis stubs: " + error);
    if (failed(mlir::verify(*module)))
      return fail("PrintSynthesis stubs produced invalid FIRRTL IR");
    llvm::json::Array summary;
    for (auto &stub : stubs) {
      llvm::json::Array fields;
      for (auto field : cast<BundleType>(stub.bundle.getResult().getType()).getElements()) {
        std::string type;
        llvm::raw_string_ostream text(type);
        field.type.print(text);
        fields.push_back(llvm::json::Object{{"name", field.name.getValue().str()}, {"type", type}});
      }
      summary.push_back(llvm::json::Object{{"target", stub.target},
          {"clock", stub.clockTarget}, {"format", stub.formatString}, {"fields", std::move(fields)}});
    }
    llvm::SmallString<256> irPath(outputDir), annoPath(outputDir), summaryPath(outputDir);
    llvm::sys::path::append(irPath, "post-print-stubs.mlir");
    llvm::sys::path::append(annoPath, "post-print-stubs-all.json");
    llvm::sys::path::append(summaryPath, "print-stubs.json");
    std::error_code ec;
    llvm::raw_fd_ostream ir(irPath, ec);
    if (ec) return fail("cannot write print stub IR: " + ec.message());
    module->print(ir); ir << '\n';
    llvm::raw_fd_ostream metadata(summaryPath, ec);
    if (ec) return fail("cannot write print stub summary: " + ec.message());
    metadata << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(summary)));
    if (failed(goldengate::emitAllAnnotations(circuit, annoPath, error)))
      return fail("cannot export print stub annotations: " + error);
    llvm::outs() << "Synthesized " << stubs.size() << " printf bundles in " << irPath << '\n';
    if (wireAutoCounterStubs || wirePrintStubs) {
      llvm::SmallVector<goldengate::WiredPrint> routes;
      if (failed(goldengate::wirePrintStubsToTop(circuit, stubs, routes, error)))
        return fail("PrintSynthesis bundle top wiring: " + error);
      if (failed(mlir::verify(*module)))
        return fail("PrintSynthesis bundle top wiring produced invalid FIRRTL IR");
      llvm::SmallString<256> wiredIR(outputDir), wiredAnnos(outputDir), wiredSummary(outputDir);
      llvm::sys::path::append(wiredIR, "post-print-wiring.mlir");
      llvm::sys::path::append(wiredAnnos, "post-print-wiring-all.json");
      llvm::sys::path::append(wiredSummary, "print-wiring.json");
      llvm::raw_fd_ostream wired(wiredIR, ec);
      if (ec) return fail("cannot write print wiring IR: " + ec.message());
      module->print(wired); wired << '\n';
      llvm::json::Array routing;
      for (auto &route : routes)
        routing.push_back(llvm::json::Object{{"source", stubs[route.stubIndex].target},
            {"absoluteSource", route.absoluteSource}, {"topTarget", route.topTarget},
            {"depth", int64_t(route.instancePath.size())}});
      llvm::raw_fd_ostream metadata(wiredSummary, ec);
      if (ec) return fail("cannot write print wiring summary: " + ec.message());
      metadata << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(routing)));
      if (failed(goldengate::emitAllAnnotations(circuit, wiredAnnos, error)))
        return fail("cannot export pending print wiring annotations: " + error);
      llvm::outs() << "Routed " << routes.size() << " printf bundles to top; clock binding pending\n";
      if (analyzeAutoCounterPrintClocks || completePrintSynthesis) {
        llvm::SmallVector<goldengate::PrintClockSource> sources;
        if (failed(goldengate::analyzePrintClockSources(circuit, stubs, routes, sources, error)))
          return fail("PrintSynthesis absolute clock sources: " + error);
        llvm::json::Array clocks;
        for (auto &source : sources)
          clocks.push_back(llvm::json::Object{{"absoluteSource", routes[source.routeIndex].absoluteSource},
              {"srcClockPort", source.sourceTarget}});
        llvm::SmallString<256> clockPath(outputDir);
        llvm::sys::path::append(clockPath, "print-clock-sources.json");
        llvm::raw_fd_ostream clockMetadata(clockPath, ec);
        if (ec) return fail("cannot write print clock sources: " + ec.message());
        clockMetadata << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(clocks)));
        llvm::outs() << "Resolved " << sources.size() << " absolute printf clock sources; loopbacks pending\n";
        if (completeAutoCounterPrintWiring || completePrintSynthesis) {
          if (failed(goldengate::completePrintClockWiring(circuit, stubs, routes, error)))
            return fail("PrintSynthesis clock loopbacks: " + error);
          if (failed(mlir::verify(*module)))
            return fail("PrintSynthesis clock loopbacks produced invalid FIRRTL IR");
          llvm::SmallString<256> completedIR(outputDir), completedAnnos(outputDir), completedFAME(outputDir);
          llvm::sys::path::append(completedIR, "post-print-clock-wiring.mlir");
          llvm::sys::path::append(completedAnnos, "post-print-clock-wiring-all.json");
          llvm::sys::path::append(completedFAME, "post-print-clock-wiring.json");
          llvm::raw_fd_ostream completed(completedIR, ec);
          if (ec) return fail("cannot write completed print wiring IR: " + ec.message());
          module->print(completed); completed << '\n';
          if (failed(goldengate::emitAllAnnotations(circuit, completedAnnos, error)))
            return fail("cannot export completed print wiring annotations: " + error);
          if (failed(goldengate::emitFAMEAnnotations(circuit, completedFAME, error)))
            return fail("cannot export completed print wiring FAME annotations: " + error);
          llvm::outs() << "Completed " << routes.size() << " printf clock bindings and output annotations\n";
          if (synthesizeAutoCounterPrintChannels || completePrintSynthesis) {
            bool complete = completeAutoCounterPrintSynthesis || completePrintSynthesis;
            if (failed(complete
                ? goldengate::completePrintSynthesis(circuit, stubs, error)
                : goldengate::synthesizePrintChannels(circuit, stubs, error)))
              return fail("PrintSynthesis channels: " + error);
            if (failed(mlir::verify(*module)))
              return fail("PrintSynthesis channels produced invalid FIRRTL IR");
            llvm::SmallString<256> channelsIR(outputDir), channelsAnnos(outputDir), channelsFAME(outputDir);
            llvm::sys::path::append(channelsIR, complete
                ? "post-print-synthesis.mlir" : "post-print-channels.mlir");
            llvm::sys::path::append(channelsAnnos, complete
                ? "post-print-synthesis-all.json" : "post-print-channels-all.json");
            llvm::sys::path::append(channelsFAME, complete
                ? "post-print-synthesis.json" : "post-print-channels.json");
            llvm::raw_fd_ostream channels(channelsIR, ec);
            if (ec) return fail("cannot write print channel IR: " + ec.message());
            module->print(channels); channels << '\n';
            if (failed(goldengate::emitAllAnnotations(circuit, channelsAnnos, error)) ||
                failed(goldengate::emitFAMEAnnotations(circuit, channelsFAME, error)))
              return fail("cannot export print channel annotations: " + error);
            llvm::outs() << (complete
                ? "Completed printf channels and bridge constructors\n"
                : "Constructed printf field and reset channels; bridge parameters pending\n");
            if (wireAutoCounterPrintReset || wirePrintReset) {
              // MidasTransforms wires trigger inputs before global reset sinks.
              unsigned consumedTriggers = 0;
              if (updatePrintBridgeClocks &&
                  failed(goldengate::wireTriggers(circuit, consumedTriggers, error)))
                return fail("PrintSynthesis TriggerWiring: " + error);
              unsigned wiredResetSinks = 0;
              if (failed(goldengate::wireGlobalReset(circuit, wiredResetSinks, error)))
                return fail("GlobalResetConditionWiring: " + error);
              if (failed(mlir::verify(*module)))
                return fail("GlobalResetConditionWiring produced invalid FIRRTL IR");
              llvm::SmallString<256> resetIR(outputDir), resetAnnos(outputDir), resetFAME(outputDir);
              llvm::sys::path::append(resetIR, "post-global-reset-wiring.mlir");
              llvm::sys::path::append(resetAnnos, "post-global-reset-wiring-all.json");
              llvm::sys::path::append(resetFAME, "post-global-reset-wiring.json");
              llvm::raw_fd_ostream reset(resetIR, ec);
              if (ec) return fail("cannot write global reset wiring IR: " + ec.message());
              module->print(reset); reset << '\n';
              if (failed(goldengate::emitAllAnnotations(circuit, resetAnnos, error)) ||
                  failed(goldengate::emitFAMEAnnotations(circuit, resetFAME, error)))
                return fail("cannot export global reset wiring annotations: " + error);
              llvm::outs() << "Wired " << wiredResetSinks << " global reset sinks\n";
              if (updatePrintBridgeClocks) {
                if (failed(goldengate::analyzeChannelClocksAndUpdateBridges(circuit, error)))
                  return fail("PrintSynthesis channel clock analysis: " + error);
                if (failed(mlir::verify(*module)))
                  return fail("PrintSynthesis channel clock analysis produced invalid FIRRTL IR");
                llvm::SmallString<256> clocksIR(outputDir), clocksAnnos(outputDir), clocksFAME(outputDir);
                llvm::sys::path::append(clocksIR, "post-print-bridge-clocks.mlir");
                llvm::sys::path::append(clocksAnnos, "post-print-bridge-clocks-all.json");
                llvm::sys::path::append(clocksFAME, "post-print-bridge-clocks.json");
                llvm::raw_fd_ostream clocks(clocksIR, ec);
                if (ec) return fail("cannot write print bridge clock IR: " + ec.message());
                module->print(clocks); clocks << '\n';
                if (failed(goldengate::emitAllAnnotations(circuit, clocksAnnos, error)) ||
                    failed(goldengate::emitFAMEAnnotations(circuit, clocksFAME, error)))
                  return fail("cannot export print bridge clock annotations: " + error);
                llvm::outs() << "Bound synthesized printf bridges to target clock domains\n";
              }
            }
          }
        }
      }
    }
    return materializePrintPayloads ? emitPrintPayloadBoundary() : 0;
  };
  if (synthesizePrintStubs) {
    std::string error;
    if (completePrintSynthesis) {
      // Extract clock sources while bridge aggregates still exist, matching
      // the Scala pre-debug boundary. Recompute the map after print channels
      // and reset wiring exist, so newly constructed PrintBridges get domains.
      if (failed(goldengate::promoteBridgePorts(circuit, error, true)))
        return fail("PrintSynthesis BridgeExtraction: " + error);
      if (updatePrintBridgeClocks &&
          failed(goldengate::analyzeChannelClocksAndUpdateBridges(circuit, error)))
        return fail("PrintSynthesis initial channel clock analysis: " + error);
    }
    if (failed(goldengate::lowerTypesWithRetainedTargets(*module, circuit, error)))
      return fail("PrintSynthesis LowerTypes: " + error);
    mlir::PassManager lowForm(module->getContext());
    lowForm.nest<CircuitOp>().addNestedPass<FModuleOp>(createExpandWhensPass());
    if (failed(lowForm.run(*module))) return fail("PrintSynthesis ExpandWhens failed");
    return emitPrintStubBoundary();
  }

  if (gateAutoCounter || gateSelectedAutoCounter || synthesizeAutoCounterValues || synthesizeAutoCounterPrints) {
    // The explicit selected boundary applies Scala's generated-cover filter.
    // The original boundary continues to accept already selected records.
    // Enabled AutoCounter remains an incremental debug pipeline boundary.
    std::string error;
    if (analyzeAutoCounterPrintClocks) {
      // Match MidasTransforms: extract the clock bridge before lowering and
      // before AutoCounter/PrintSynthesis. Its clock output becomes a top input.
      if (failed(goldengate::promoteBridgePorts(circuit, error, true)))
        return fail("PrintSynthesis BridgeExtraction: " + error);
      if (failed(mlir::verify(*module)))
        return fail("PrintSynthesis BridgeExtraction produced invalid FIRRTL IR");
      llvm::SmallString<256> firPath(outputDir), annoPath(outputDir);
      llvm::sys::path::append(firPath, "post-bridge-extraction.fir");
      llvm::sys::path::append(annoPath, "post-bridge-extraction-all.json");
      std::error_code ec;
      llvm::raw_fd_ostream firOut(firPath, ec);
      if (ec) return fail("cannot write printf bridge extraction: " + ec.message());
      if (failed(exportFIRFile(*module, firOut, std::nullopt, exportFIRVersion)))
        return fail("cannot export printf bridge extraction FIRRTL");
      if (failed(goldengate::emitAllAnnotations(circuit, annoPath, error)))
        return fail("cannot export printf bridge extraction annotations: " + error);
    }
    if (failed(goldengate::lowerTypesWithRetainedTargets(*module, circuit, error)))
      return fail("retained annotation LowerTypes: " + error);
    // SFC MiddleFirrtlToLowFirrtl expands whens before AutoCounter: named
    // events declared inside a when must dominate the appended reset gates.
    mlir::PassManager lowForm(module->getContext());
    lowForm.nest<CircuitOp>().addNestedPass<FModuleOp>(createExpandWhensPass());
    if (failed(lowForm.run(*module)))
      return fail("AutoCounter ExpandWhens failed");
    llvm::SmallVector<goldengate::AutoCounterEvent> events;
    llvm::SmallVector<llvm::StringRef> coverModules;
    std::unique_ptr<llvm::MemoryBuffer> coverBuffer;
    if (gateSelectedAutoCounter || synthesizeAutoCounterValues || synthesizeAutoCounterPrints) {
      llvm::SmallString<256> coverPath(outputDir);
      llvm::sys::path::append(coverPath, "autocounter-covermodules.txt");
      if (llvm::sys::fs::exists(coverPath)) {
        auto file = llvm::MemoryBuffer::getFile(coverPath);
        if (!file)
          return fail("cannot read AutoCounter cover modules: " +
                      file.getError().message());
        coverBuffer = std::move(*file);
        // Source.getLines accepts LF, CRLF, and CR. Preserve empty lines and
        // whitespace verbatim: they select nothing unless an exact name exists.
        llvm::StringRef remaining = coverBuffer->getBuffer();
        while (!remaining.empty()) {
          auto end = remaining.find_first_of("\r\n");
          coverModules.push_back(remaining.take_front(end));
          if (end == llvm::StringRef::npos)
            break;
          bool cr = remaining[end] == '\r';
          remaining = remaining.drop_front(end + 1);
          if (cr)
            remaining.consume_front("\n");
        }
      }
    }
    auto analyzed = (gateSelectedAutoCounter || synthesizeAutoCounterValues || synthesizeAutoCounterPrints)
        ? goldengate::analyzeSelectedAutoCounterEvents(
              circuit, coverModules, events, error)
        : goldengate::analyzeAutoCounterEvents(circuit, events, error);
    if (failed(analyzed) || failed(goldengate::gateAutoCounterEventsWithReset(
                                circuit, events, error)))
      return fail("AutoCounter reset gating: " + error);
    if (synthesizeAutoCounterValues || synthesizeAutoCounterPrints) {
      // Reset gating renamed the selected targets; resolve their new SSA values
      // before synthesizing state and comparisons against the retained records.
      events.clear();
      llvm::SmallVector<goldengate::AutoCounterPrintfValue> values;
      llvm::SmallVector<goldengate::AutoCounterPrintf> prints;
      if (failed(goldengate::analyzeSelectedAutoCounterEvents(
              circuit, coverModules, events, error)))
        return fail("AutoCounter printf selection: " + error);
      if (synthesizeAutoCounterPrints) {
        if (failed(goldengate::synthesizeAutoCounterPrintf(circuit, events, prints, error)))
          return fail("AutoCounter printf: " + error);
        for (auto &print : prints) values.push_back(print.value);
      } else if (failed(goldengate::synthesizeAutoCounterPrintfValues(
                     circuit, events, values, error)))
        return fail("AutoCounter printf values: " + error);
      llvm::json::Array summary;
      for (auto &value : values) {
        auto reg = cast<RegResetOp>(value.state.getDefiningOp());
        summary.push_back(llvm::json::Object{
            {"target", value.source.target},
            {"clock", value.source.clockTarget},
            {"reset", value.source.resetTarget},
            {"label", value.source.label},
            {"mode", value.mode == goldengate::AutoCounterMode::Accumulate
                         ? "Accumulate" : "Identity"},
            {"state", reg.getName().str()},
            {"state_width", *cast<UIntType>(value.state.getType()).getWidth()},
            {"event_width", *cast<UIntType>(value.source.event.getType()).getWidth()}});
      }
      llvm::SmallString<256> summaryPath(outputDir);
      llvm::sys::path::append(summaryPath, "autocounter-printf-values.json");
      std::error_code ec;
      llvm::raw_fd_ostream out(summaryPath, ec);
      if (ec) return fail("cannot write AutoCounter values: " + ec.message());
      out << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(summary)));
    }
    if (synthesizeAutoCounterStubs) return emitPrintStubBoundary();
    if (failed(mlir::verify(*module)))
      return fail("AutoCounter reset gating produced invalid FIRRTL IR");
    llvm::SmallString<256> irPath(outputDir), annoPath(outputDir);
    llvm::sys::path::append(irPath, synthesizeAutoCounterPrints
        ? "post-autocounter-printf.mlir" : synthesizeAutoCounterValues
        ? "post-autocounter-printf-values.mlir" : "post-autocounter-reset-gate.mlir");
    llvm::sys::path::append(annoPath, synthesizeAutoCounterPrints
        ? "post-autocounter-printf-all.json" : synthesizeAutoCounterValues
        ? "post-autocounter-printf-values-all.json" : "post-autocounter-reset-gate-all.json");
    std::error_code writeError;
    llvm::raw_fd_ostream irOut(irPath, writeError);
    if (writeError)
      return fail("cannot write AutoCounter IR: " + writeError.message());
    module->print(irOut);
    irOut << '\n';
    // Keep the lowered boundary in the FIRRTL dialect: LowerTypes may emit
    // multibit_mux operations that CIRCT's FIR text exporter cannot represent.
    if (failed(goldengate::emitAllAnnotations(circuit, annoPath, error)))
      return fail("cannot export AutoCounter reset-gate boundary: " + error);
    llvm::outs() << (synthesizeAutoCounterPrints ? "Synthesized printf operations for " : synthesizeAutoCounterValues ? "Synthesized printf values for " : "Gated ")
                 << events.size() << " selected AutoCounter events in " << irPath << '\n';
    return 0;
  }

  if (analyzeAutoILA || wireILAProbes || wireILAWrapper) {
    std::string error;
    if (failed(goldengate::lowerTypesWithRetainedTargets(*module, circuit, error)))
      return fail("retained annotation LowerTypes: " + error);
    if (failed(emitAutoILAAnalysis(circuit, outputDir, error)))
      return fail("AutoILA analysis: " + error);
    if (wireILAProbes || wireILAWrapper) {
      llvm::SmallVector<goldengate::WiredILAProbe> routes;
      if (failed(goldengate::wireAutoILAProbesToTop(circuit, routes, error)))
        return fail("AutoILA top wiring: " + error);
      if (failed(mlir::verify(*module))) return fail("AutoILA top wiring produced invalid FIRRTL IR");
      llvm::json::Array summary;
      for (auto &route : routes)
        summary.push_back(llvm::json::Object{
            {"index", route.source.index}, {"target", route.source.target},
            {"width", route.source.width}, {"top_target", route.topTarget}});
      if (wireILAWrapper) {
        goldengate::ILAWrapperOptions options{circuit.getName().str()};
        for (auto attr : circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations")) {
          auto dict = mlir::dyn_cast<mlir::DictionaryAttr>(attr);
          auto cls = dict ? dict.getAs<mlir::StringAttr>("class") : mlir::StringAttr();
          if (cls && cls.getValue() == "midas.stage.OutputBaseFilenameAnnotation") {
            auto name = dict.getAs<mlir::StringAttr>("name");
            if (!name) return fail("AutoILA output base filename is not a string");
            options.outputBaseFilename = name.getValue().str();
            break;
          }
        }
        circt::firrtl::InstanceOp wrapper;
        if (failed(goldengate::attachAutoILAWrapper(circuit, routes, options, wrapper, error)))
          return fail("AutoILA wrapper: " + error);
        unsigned clocks = 0;
        if (wrapper && failed(goldengate::wireHostClock(circuit, clocks, error, true)))
          return fail("AutoILA wrapper clock: " + error);
        if (failed(mlir::verify(*module))) return fail("AutoILA wrapper produced invalid FIRRTL IR");
        if (wrapper)
          for (unsigned i = 0; i < routes.size(); ++i)
            (*summary[i].getAsObject())["wrapper_target"] =
                "~" + circuit.getName().str() + "|" + circuit.getName().str() +
                ">" + wrapper.getName().str() + "." + wrapper.getPortName(i + 1).str();
      }
      llvm::SmallString<256> irPath(outputDir), routePath(outputDir), annoPath(outputDir);
      llvm::sys::path::append(irPath, wireILAWrapper ? "post-autoila-wrapper.mlir" : "post-autoila-top-wiring.mlir");
      llvm::sys::path::append(routePath, "autoila-routes.json");
      llvm::sys::path::append(annoPath, wireILAWrapper ? "post-autoila-wrapper-all.json" : "post-autoila-top-wiring-all.json");
      std::error_code ec;
      llvm::raw_fd_ostream irOut(irPath, ec);
      if (ec) return fail("cannot write AutoILA top wiring: " + ec.message());
      module->print(irOut); irOut << '\n'; irOut.close();
      llvm::raw_fd_ostream routeOut(routePath, ec);
      if (ec) return fail("cannot write AutoILA routes: " + ec.message());
      routeOut << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(summary)));
      if (failed(goldengate::emitAllAnnotations(circuit, annoPath, error)))
        return fail("AutoILA top wiring annotations: " + error);
      llvm::outs() << "Wired " << routes.size() << (wireILAWrapper ? " CIRCT AutoILA probes to wrapper inputs in " : " CIRCT AutoILA probes to top outputs in ") << irPath << '\n';
    }
    return 0;
  }

  if (analyzeAutoCounter) {
    std::string error;
    if (mlir::failed(goldengate::lowerTypesWithRetainedTargets(
            *module, circuit, error)))
      return fail("retained annotation LowerTypes: " + error);
    llvm::SmallVector<goldengate::AutoCounterEvent> events;
    if (mlir::failed(goldengate::analyzeAutoCounterEvents(circuit, events,
                                                          error)))
      return fail("AutoCounter analysis: " + error);
    llvm::json::Array summary;
    for (auto &event : events)
      summary.push_back(llvm::json::Object{
          {"module", event.module.getName().str()},
          {"target", event.target},
          {"clock", event.clockTarget},
          {"reset", event.resetTarget},
          {"label", event.label},
          {"event_op", event.event.getDefiningOp()
                           ? event.event.getDefiningOp()->getName().getStringRef().str()
                           : "firrtl.port"}});
    llvm::SmallString<256> path(outputDir);
    llvm::sys::path::append(path, "autocounter-events.json");
    std::error_code writeError;
    llvm::raw_fd_ostream out(path, writeError);
    if (writeError)
      return fail("cannot write AutoCounter analysis: " +
                  writeError.message());
    out << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(summary)));
    llvm::outs() << "Resolved " << events.size()
                 << " AutoCounter events in " << path << '\n';
    return 0;
  }

  auto extractModelBoundary = [&]() -> int {
    std::string error;
    unsigned promoted = 0;
    if (mlir::failed(goldengate::extractModels(circuit, promoted, error)))
      return fail("ExtractModel: " + error);
    if (mlir::failed(mlir::verify(*module)))
      return fail("ExtractModel produced invalid FIRRTL IR");
    llvm::SmallString<256> firPath(outputDir), annotationPath(outputDir);
    llvm::sys::path::append(firPath, "post-extract-model.fir");
    llvm::sys::path::append(annotationPath, "post-extract-model-all.json");
    std::error_code writeError;
    llvm::raw_fd_ostream firOut(firPath, writeError);
    if (writeError)
      return fail("cannot write extracted model FIRRTL: " +
                  writeError.message());
    if (mlir::failed(exportFIRFile(*module, firOut, std::nullopt,
                                  exportFIRVersion)))
      return fail("cannot export extracted model FIRRTL");
    if (mlir::failed(goldengate::emitAllAnnotations(circuit, annotationPath,
                                                    error)))
      return fail("ExtractModel annotation emission: " + error);
    llvm::outs() << "Promoted " << promoted << " model instances in "
                 << firPath << '\n';
    return 0;
  };

  if (analyzeSRAMChannels || rewriteSRAMClocks || rewriteSRAMFAME || rewriteSRAMTransport || rewriteSRAMParentFAME || rewriteSRAMModels || rewriteSRAMHardware) {
    std::string error;
    unsigned wrapped = 0, promoted = 0;
    if (failed(goldengate::prepareSRAMModelChannels(
            *module, circuit, wrapped, promoted, error)))
      return fail("SRAM model channels: " + error);
    auto modelDependencies = goldengate::analyzeSRAMModelDependencies(circuit, error);
    if (!modelDependencies)
      return fail("SRAM model dependencies: " + error);
    llvm::json::Array dependencies;
    for (auto model : *modelDependencies)
      for (const auto &output : model.outputs) {
        llvm::json::Array inputs;
        for (const auto &input : output.inputChannels) inputs.push_back(input);
        dependencies.push_back(llvm::json::Object{
            {"module", model.module.getName().str()},
            {"output_channel", output.outputChannel},
            {"input_channels", std::move(inputs)}});
      }
    llvm::SmallString<256> dependencyPath(outputDir);
    llvm::sys::path::append(dependencyPath, "post-sram-channel-dependencies.json");
    std::error_code dependencyError;
    llvm::raw_fd_ostream dependencyOut(dependencyPath, dependencyError);
    if (dependencyError) return fail("cannot write SRAM channel dependencies");
    dependencyOut << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(dependencies)));
    unsigned clockModels = 0;
    if (rewriteSRAMHardware &&
        failed(goldengate::rewriteSRAMTimingHardware(circuit, clockModels, error)))
      return fail("SRAM simulator hardware: " + error);
    if (rewriteSRAMModels &&
        failed(goldengate::rewriteSRAMTimingModels(circuit, clockModels, error)))
      return fail("SRAM timing models: " + error);
    if (rewriteSRAMClocks &&
        failed(goldengate::rewriteSRAMVirtualClocks(circuit, clockModels, error)))
      return fail("SRAM virtual clocks: " + error);
    if (rewriteSRAMTransport &&
        failed(goldengate::rewriteSRAMPipeTransport(circuit, clockModels, error)))
      return fail("SRAM pipe transport: " + error);
    if (rewriteSRAMParentFAME &&
        failed(goldengate::rewriteSRAMParentFAME(circuit, clockModels, error)))
      return fail("SRAM parent FAME: " + error);
    if (rewriteSRAMFAME &&
        failed(goldengate::rewriteSRAMFAME(circuit, clockModels, error)))
      return fail("SRAM FAME: " + error);
    if (failed(mlir::verify(*module)))
      return fail("SRAM clock/channel boundary produced invalid FIRRTL IR");
    llvm::SmallString<256> firPath(outputDir), annotationPath(outputDir);
    llvm::sys::path::append(firPath, rewriteSRAMHardware ? "post-sram-hardware.fir" : rewriteSRAMModels ? "post-sram-models.fir" : rewriteSRAMParentFAME ? "post-sram-parent-fame.fir" : rewriteSRAMTransport ? "post-sram-transport.fir" : rewriteSRAMFAME ? "post-sram-fame.fir" : rewriteSRAMClocks ? "post-sram-clocks.fir"
                                                   : "post-sram-channels.fir");
    llvm::sys::path::append(annotationPath, rewriteSRAMHardware ? "post-sram-hardware-all.json" : rewriteSRAMModels ? "post-sram-models-all.json" : rewriteSRAMParentFAME ? "post-sram-parent-fame-all.json" : rewriteSRAMTransport ? "post-sram-transport-all.json" : rewriteSRAMFAME ? "post-sram-fame-all.json" : rewriteSRAMClocks ? "post-sram-clocks-all.json"
                                                          : "post-sram-channels-all.json");
    std::error_code ec;
    llvm::raw_fd_ostream out(firPath, ec);
    // Keep this semantic comparison boundary readable by the pinned SFC
    // oracle. CIRCT handles version-specific statements during export; the
    // old parser also requires connections on one line. Keep the margin below
    // PrettyPrinter's 32767 sentinel so mandatory newlines still break.
    if (ec || failed(exportFIRFile(*module, out, 16384,
                                  FIRVersion(1, 2, 0))))
      return fail("cannot export SRAM channel FIRRTL");
    if (failed(goldengate::emitAllAnnotations(circuit, annotationPath, error)))
      return fail("cannot export SRAM channel annotations: " + error);
    llvm::outs() << "Prepared channels for " << wrapped << " SRAM wrappers after "
                 << promoted << " promotions in " << firPath << '\n';
    if (rewriteSRAMModels) {
      if (failed(goldengate::emitOutputFiles(circuit, outputDir, "post-sram-models", error)))
        return fail("SRAM collateral emission: " + error);
      llvm::outs() << "Materialized native timing models and XDC for " << clockModels
                   << " SRAM definitions\n";
    }
    if (rewriteSRAMFAME)
      llvm::outs() << "Constructed virtual-clock FAME FSMs for " << clockModels
                   << " SRAM definitions\n";
    if (rewriteSRAMParentFAME)
      llvm::outs() << "Constructed parent/SRAM FAME FSMs before pipe transport for "
                   << clockModels << " SRAM definitions\n";
    if (rewriteSRAMTransport)
      llvm::outs() << "Constructed parent/SRAM FAME FSMs and internal pipe transport for "
                   << clockModels << " SRAM definitions\n";
    if (rewriteSRAMClocks)
      llvm::outs() << "Constructed virtual clock hardware for " << clockModels
                   << " SRAM definitions and every promoted instance\n";
    return 0;
  }

  if (labelSRAMs) {
    std::string error;
    // This optional transform precedes LowerTypes in MidasTransforms. Resolve
    // CHIRRTL memories without splitting aggregate data or their identities.
    mlir::PassManager normalization(&context);
    normalization.nest<CircuitOp>().addNestedPass<FModuleOp>(createLowerCHIRRTLPass());
    normalization.addNestedPass<CircuitOp>(createInferWidthsPass());
    normalization.addNestedPass<CircuitOp>(createInferResetsPass());
    if (failed(normalization.run(*module)))
      return fail("SRAM high-form normalization failed");
    unsigned extracted = 0;
    if (failed(goldengate::labelSRAMModels(circuit, extracted, error)))
      return fail("LabelSRAMModels: " + error);
    if (failed(mlir::verify(*module)))
      return fail("LabelSRAMModels produced invalid FIRRTL IR");
    llvm::SmallString<256> irPath(outputDir), annotationPath(outputDir);
    llvm::sys::path::append(irPath, "post-wrap-sram-models.mlir");
    llvm::sys::path::append(annotationPath, "post-wrap-sram-models-all.json");
    std::error_code ec;
    llvm::raw_fd_ostream out(irPath, ec);
    if (ec) return fail("cannot write SRAM wrapper IR: " + ec.message());
    module->print(out); out << '\n'; out.close();
    if (failed(goldengate::emitAllAnnotations(circuit, annotationPath, error)))
      return fail("cannot export SRAM wrapper annotations: " + error);
    llvm::outs() << "Extracted " << extracted << " CIRCT SRAM models in " << irPath << '\n';
    return extractSRAMs ? extractModelBoundary() : 0;
  }

  if (lowerTypes) {
    std::string error;
    if (mlir::failed(goldengate::lowerTypesWithRetainedTargets(
            *module, circuit, error)))
      return fail("LowerTypes: " + error);
    if (mlir::failed(mlir::verify(*module)))
      return fail("LowerTypes produced invalid FIRRTL IR");
    llvm::SmallString<256> irPath(outputDir), annotationPath(outputDir);
    llvm::sys::path::append(irPath, "post-lower-types.mlir");
    llvm::sys::path::append(annotationPath, "post-lower-types-all.json");
    std::error_code writeError;
    llvm::raw_fd_ostream irOut(irPath, writeError);
    if (writeError)
      return fail("cannot write lowered MLIR: " + writeError.message());
    module->print(irOut);
    irOut << '\n';
    if (mlir::failed(goldengate::emitAllAnnotations(circuit, annotationPath,
                                                    error)))
      return fail("cannot export lowered annotations: " + error);
    llvm::outs() << "Lowered FIRRTL types in " << irPath << '\n';
    return 0;
  }

  // Resolve aggregate annotation paths against FIRRTL port types before any
  // lowering changes the port list.  Field IDs, rather than spellings, are the
  // stable identity needed to transfer these annotations through LowerTypes.
  if (resolveDontTouch) {
    auto raw = circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations");
    if (!raw)
      return fail("input has no retained annotations");
    llvm::json::Array targets;
    for (auto attr : raw) {
      Annotation annotation(attr);
      if (!annotation.isClass(goldengate::AnnotationClasses::DontTouch))
        continue;
      auto spelling = annotation.getMember<mlir::StringAttr>("target");
      if (!spelling)
        return fail("DontTouchAnnotation has no target");
      std::string error;
      auto target = goldengate::resolveAnnotationTarget(
          circuit, spelling.getValue(), error);
      if (!target || !target->port) {
        std::string internalError;
        auto *declaration = goldengate::resolveInternalAnnotationTarget(
            circuit, spelling.getValue(), internalError);
        if (!declaration)
          return fail("unresolved DontTouch target " +
                      spelling.getValue().str() + ": " + internalError);
        targets.push_back(llvm::json::Object{
            {"source", spelling.getValue().str()},
            {"declaration", declaration->getAttrOfType<mlir::StringAttr>(
                                 "name").getValue().str()},
            {"operation", declaration->getName().getStringRef().str()}});
        continue;
      }
      targets.push_back(llvm::json::Object{
          {"source", spelling.getValue().str()},
          {"module", target->module.getModuleName().str()},
          {"port", target->module.getPortName(*target->port).str()},
          {"field_id", *target->fieldID},
          {"ground_port", target->groundPortName}});
    }
    llvm::SmallString<256> path(outputDir);
    llvm::sys::path::append(path, "resolved-dont-touch.json");
    std::error_code writeError;
    llvm::raw_fd_ostream out(path, writeError);
    if (writeError)
      return fail("cannot write resolved targets: " + writeError.message());
    out << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(targets)));
    llvm::outs() << "Resolved DontTouch targets in " << path << '\n';
    return 0;
  }

  if (addHostControl) {
    FModuleOp model;
    for (auto &op : circuit.getBodyBlock()->getOperations())
      if (auto candidate = mlir::dyn_cast<FModuleOp>(&op);
          candidate && candidate.getName() == argv[7])
        model = candidate;
    if (!model)
      return fail("FAME model module missing: " + std::string(argv[7]));
    std::string rewriteError;
    if (mlir::failed(goldengate::addFAMEHostControl(circuit, model,
                                                   rewriteError)))
      return fail("FAME host-control construction: " + rewriteError);
    if (mlir::failed(mlir::verify(*module)))
      return fail("FAME host-control construction produced invalid FIRRTL IR");
    llvm::SmallString<256> rewrittenPath(outputDir);
    llvm::sys::path::append(rewrittenPath, "host-control.mlir");
    std::error_code writeError;
    llvm::raw_fd_ostream rewrittenOut(rewrittenPath, writeError);
    if (writeError)
      return fail("cannot write host-control MLIR: " + writeError.message());
    module->print(rewrittenOut);
    rewrittenOut << '\n';
    llvm::outs() << "Added FAME host controls in " << rewrittenPath << '\n';
    return 0;
  }

  // Exercise the FAME channel-control rewrites on an already decoupled module.
  // This is an intermediate CIRCT IR boundary while model port conversion is
  // being ported; normal handoff ingestion retains the original path below.
  if (rewriteOutputValids) {
    auto dependencyBuffer = llvm::MemoryBuffer::getFile(argv[7]);
    if (!dependencyBuffer)
      return fail("cannot read FAME dependency analysis");
    auto parsed = llvm::json::parse((*dependencyBuffer)->getBuffer());
    auto *object = parsed ? parsed->getAsObject() : nullptr;
    auto *rows = object ? object->getArray("local_channel_dependencies")
                        : nullptr;
    auto *channelPorts = object ? object->getArray("channel_ports") : nullptr;
    auto *channelConnections =
        object ? object->getArray("channel_connections") : nullptr;
    if (!rows || !channelPorts || !channelConnections)
      return fail("analysis has no local dependencies or channels");
    std::map<std::string,
             llvm::SmallVector<goldengate::LocalChannelDependency>> byModule;
    // FAMETransformAnnotation selects models independently of their channels.
    // Older boundary reports omit this field and derive selection from rows.
    std::optional<std::set<std::string>> selectedModules;
    if (auto *selection = object->get("transformed_modules")) {
      auto *names = selection->getAsArray();
      if (!names)
        return fail("malformed FAME transformed module analysis");
      selectedModules.emplace();
      for (const auto &name : *names) {
        auto spelling = name.getAsString();
        if (!spelling || spelling->empty())
          return fail("malformed FAME transformed module name");
        selectedModules->insert(spelling->str());
        byModule.try_emplace(spelling->str());
      }
    }
    auto isSelected = [&](llvm::StringRef name) {
      return !selectedModules || selectedModules->count(name.str());
    };
    std::map<std::string, llvm::SmallVector<std::string>> inputsByModule;
    std::map<std::string, llvm::SmallVector<std::string>> outputsByModule;
    std::map<std::string, std::map<std::string, std::optional<std::string>>>
        channelClocksByModule;
    for (auto &row : *channelPorts) {
      auto *entry = row.getAsObject();
      auto moduleName = entry ? entry->getString("module") : std::nullopt;
      auto channelName = entry ? entry->getString("name") : std::nullopt;
      auto direction = entry ? entry->getString("direction") : std::nullopt;
      if (!moduleName || !channelName || !direction)
        return fail("malformed channel port analysis");
      auto *clock = entry->get("clock_port");
      if (!clock || (!clock->getAsNull() && !clock->getAsString()))
        return fail("malformed channel clock analysis");
      channelClocksByModule[moduleName->str()][channelName->str()] =
          clock->getAsString()
              ? std::optional<std::string>(clock->getAsString()->str())
              : std::nullopt;
      if (*direction == "input")
        inputsByModule[moduleName->str()].push_back(channelName->str());
      if (*direction == "output")
        outputsByModule[moduleName->str()].push_back(channelName->str());
      // Scala transforms selected models even when they have no outputs.
      // Such models have no local output dependency rows, but still need
      // input fired state, completion/readies, and buffered target clocks.
      if (isSelected(*moduleName))
        byModule.try_emplace(moduleName->str());
    }
    for (auto &row : *rows) {
      auto *entry = row.getAsObject();
      auto moduleName = entry ? entry->getString("module") : std::nullopt;
      auto outputName = entry ? entry->getString("output_channel")
                              : std::nullopt;
      auto *inputs = entry ? entry->getArray("input_channels") : nullptr;
      auto *unresolved = entry ? entry->getArray("unresolved_ports") : nullptr;
      auto *causes = entry ? entry->getArray("unresolved_causes") : nullptr;
      if (!moduleName || !outputName || !inputs || !unresolved || !causes)
        return fail("malformed local channel dependency");
      goldengate::LocalChannelDependency dependency;
      dependency.outputChannel = outputName->str();
      auto copyStrings = [&](const llvm::json::Array &from,
                             std::vector<std::string> &to) {
        for (const auto &value : from) {
          auto spelling = value.getAsString();
          if (!spelling)
            return false;
          to.push_back(spelling->str());
        }
        return true;
      };
      if (!copyStrings(*inputs, dependency.inputChannels) ||
          !copyStrings(*unresolved, dependency.unresolvedPorts) ||
          !copyStrings(*causes, dependency.unresolvedCauses))
        return fail("malformed local channel dependency names");
      if (isSelected(*moduleName))
        byModule[moduleName->str()].push_back(std::move(dependency));
    }
    llvm::SmallVector<goldengate::FAMEModelControlPlan, 0> controlPlans;
    for (auto &[moduleName, dependencies] : byModule) {
      FModuleOp model;
      for (auto &op : circuit.getBodyBlock()->getOperations())
        if (auto candidate = mlir::dyn_cast<FModuleOp>(&op);
            candidate && candidate.getName() == moduleName)
          model = candidate;
      if (!model)
        return fail("FAME model module missing: " + moduleName);
      std::string rewriteError;
      // FAMETransformer.isClockChannel examines this model's input payloads,
      // not names from circuit-wide channel connections. A data channel in a
      // non-hub may share a name with another model's explicit clock channel.
      std::set<std::string> clockChannelPorts;
      llvm::SmallVector<std::string> dataInputs;
      for (const auto &name : inputsByModule[moduleName]) {
        BundleType payload;
        for (unsigned i = 0; i < model.getNumPorts(); ++i)
          if (model.getPortName(i) == name + "_sink" &&
              model.getPortDirection(i) == Direction::In)
            payload = mlir::dyn_cast<BundleType>(model.getPorts()[i].type);
        if (!payload)
          return fail("missing decoupled input channel in " + moduleName +
                      ": " + name);
        auto bits = payload.getElementIndex("bits");
        bool clockPayload = bits &&
            mlir::isa<ClockType>(payload.getElements()[*bits].type);
        if (clockPayload) {
          if (channelClocksByModule[moduleName].at(name))
            return fail("clock channel has an associated clock in " +
                        moduleName + ": " + name);
          clockChannelPorts.insert(name);
        } else {
          dataInputs.push_back(name);
        }
      }
      inputsByModule[moduleName] = std::move(dataInputs);
      // FAMETransformer uses And.reduce on data channel conditions, whose
      // Scala implementation requires a nonempty sequence. A clock channel
      // alone does not satisfy that contract. Diagnose before clock rewrites.
      if (inputsByModule[moduleName].empty() &&
          outputsByModule[moduleName].empty())
        return fail("FAME model has no data channels: " + moduleName);
      // No explicit target-clock channel denotes a non-hub single-clock
      // model. SFC gives its VirtualClockChannel constant valid/enable bits.
      // Preserve each data channel's optional clock association: Some(clock)
      // inputs reset fired, whereas None channels reset unfired.
      if (clockChannelPorts.size() > 1)
        return fail("FAME control boundary supports one target clock channel "
                    "per model: " + moduleName);
      bool virtualClock = clockChannelPorts.empty();
      llvm::StringRef clockName = virtualClock ? llvm::StringRef()
                                               : *clockChannelPorts.begin();
      mlir::Value inputEnable, outputEnable;
      goldengate::FAMEModelControlPlan controlPlan;
      controlPlan.model = model;
      controlPlan.clockChannel = clockName.str();
      controlPlan.dependencies.assign(dependencies.begin(), dependencies.end());
      mlir::OpBuilder builder(&model.getBodyBlock()->front());
      if (virtualClock) {
        std::set<std::string> clocks;
        for (const auto &[name, clock] : channelClocksByModule[moduleName])
          if (clock)
            clocks.insert(*clock);
        if (clocks.size() > 1)
          return fail("virtual-clock model has multiple channel clocks: " +
                      moduleName);
        // The virtual token has no decoupled port. Buffer constant one at
        // completion and gate all reads of the original single target clock,
        // exactly as FAMETransformer.targetClockMetadata does for non-hubs.
        std::optional<std::string> targetClock;
        for (unsigned i = 0; i < model.getNumPorts(); ++i)
          if (model.getPortDirection(i) == Direction::In &&
              model.getPortName(i) != "hostClock" &&
              mlir::isa<ClockType>(model.getPorts()[i].type)) {
            if (targetClock)
              return fail("virtual-clock model has multiple target clocks: " +
                          moduleName);
            targetClock = model.getPortName(i).str();
          }
        if (!targetClock || (!clocks.empty() && *clocks.begin() != *targetClock))
          return fail("virtual-clock model lacks its associated target clock: " +
                      moduleName);
        auto controls = goldengate::constructFAMEVirtualClockControls(
            circuit, model, *targetClock, rewriteError);
        if (!controls)
          return fail("FAME virtual-clock construction: " + rewriteError);
        inputEnable = controls->inputEnable;
        outputEnable = controls->outputEnable;
        controlPlan.clocks.push_back(*controls);
      } else {
        std::string clockSinkName = (clockName + "_sink").str();
        mlir::Value clockPort;
        for (unsigned i = 0, n = model.getPorts().size(); i < n; ++i)
          if (model.getPortName(i) == clockSinkName &&
              model.getPortDirection(i) == Direction::In)
            clockPort = model.getBodyBlock()->getArgument(i);
        outputEnable = goldengate::lookupFAMEClockEnable(
            model, clockName, rewriteError);
        if (!clockPort || !outputEnable)
          return fail("FAME clock port or enable register missing in " +
                      moduleName + ": " + rewriteError);
        mlir::Value clockBits =
            builder.create<SubfieldOp>(model.getLoc(), clockPort, "bits");
        inputEnable =
            builder.create<AsUIntPrimOp>(model.getLoc(), clockBits).getResult();
        controlPlan.clocks.push_back({clockName.str(), inputEnable, outputEnable});
      }
      llvm::SmallVector<goldengate::FAMEFiredChannel> firedChannels;
      auto addFiredChannel = [&](const std::string &name, bool isInput) {
        const auto &clock = channelClocksByModule[moduleName].at(name);
        if (!clock && !virtualClock) {
          rewriteError = "channel has no associated clock: " + name;
          return false;
        }
        mlir::Value enable = inputEnable;
        if (clock && !isInput) {
          enable = outputEnable;
          if (virtualClock)
            enable = goldengate::lookupFAMEClockEnable(
                model, *clock, rewriteError);
          if (!enable) {
            rewriteError = "buffered channel clock enable for " + name +
                           ": " + rewriteError;
            return false;
          }
        }
        firedChannels.push_back({name, isInput, enable, bool(clock)});
        controlPlan.channels.push_back({name, isInput ? Direction::In : Direction::Out, clock});
        return true;
      };
      for (const auto &name : inputsByModule[moduleName])
        if (!addFiredChannel(name, true))
          return fail("FAME fired-state metadata: " + rewriteError);
      for (const auto &name : outputsByModule[moduleName])
        if (!addFiredChannel(name, false))
          return fail("FAME fired-state metadata: " + rewriteError);
      controlPlans.push_back(std::move(controlPlan));
    }
    std::string controlError;
    if (failed(goldengate::rewriteFAMEModelControls(circuit, controlPlans, controlError)))
      return fail("FAME model-control composition: " + controlError);
    if (mlir::failed(mlir::verify(*module)))
      return fail("FAME channel-control rewrites produced invalid FIRRTL IR");
    llvm::SmallString<256> rewrittenPath(outputDir);
    llvm::sys::path::append(rewrittenPath, "output-valid.mlir");
    std::error_code writeError;
    llvm::raw_fd_ostream rewrittenOut(rewrittenPath, writeError);
    if (writeError)
      return fail("cannot write rewritten MLIR: " + writeError.message());
    module->print(rewrittenOut);
    rewrittenOut << '\n';
    llvm::outs() << "Rewrote FAME channel controls and fired state in "
                 << rewrittenPath << '\n';
    return 0;
  }

  // The importer already validates the annotation JSON. Reparse it here for
  // diagnostic inventory reporting. Legacy production needs no separate tree;
  // native production uses one only for the mirrored handoff check above.
  auto parsedAnnotations = llvm::json::parse(
      sourceMgr.getMemoryBuffer(annotationBufferID)->getBuffer());
  if (!parsedAnnotations || !parsedAnnotations->getAsArray())
    return fail("annotation file must contain a JSON array");

  // CIRCT's FIR parser leaves unknown Golden Gate classes as rawAnnotations.
  // Keep them in the IR until a dedicated GG pass has explicitly consumed or
  // transferred each class. Count the imported attributes, not just the JSON.
  auto rawAnnotations = circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations");
  if (!rawAnnotations && parsedAnnotations->getAsArray()->empty()) {
    rawAnnotations = mlir::ArrayAttr::get(&context, {});
    circuit->setAttr("rawAnnotations", rawAnnotations);
  }
  if (!rawAnnotations)
    return fail("CIRCT did not retain the input annotations");
  // The current FireSim generator writes the same annotations into the FIRRTL
  // 3.3 header and the separate .anno.json. The native handoff provides both. Only
  // remove the second copy when every imported attribute matches in order.
  auto externalCount = parsedAnnotations->getAsArray()->size();
  if (deduplicateMirroredAnnotations(externalCount)) {
    rawAnnotations = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
    deduplicatedEmbeddedAnnotations = true;
  }
  std::map<std::string, unsigned> classes;
  for (auto attr : rawAnnotations) {
    Annotation annotation(attr);
    ++classes[annotation.getClass().empty() ? "<classless>"
                                           : annotation.getClass().str()];
  }
  // FIRRTL 3.3 files may also embed an annotation array. The imported IR must
  // include at least every class supplied in the separate handoff JSON.
  std::map<std::string, unsigned> externalClasses;
  for (const auto &value : *parsedAnnotations->getAsArray()) {
    auto *object = value.getAsObject();
    if (!object)
      return fail("annotation array contains a non-object entry");
    auto name = object->getString("class");
    ++externalClasses[name ? name->str() : "<classless>"];
  }
  for (const auto &[name, count] : externalClasses)
    if (classes[name] < count)
      return fail("CIRCT lost input annotations of class " + name);

  if (materializeRAM) {
    FModuleOp wrapper, implementation;
    for (auto m : circuit.getOps<FModuleOp>()) if (m.getName() == argv[7]) wrapper = m;
    std::string error;
    goldengate::RAMModelParameters parameters;
    if (failed(goldengate::materializeRAMModel(circuit, wrapper, implementation, parameters, error)))
      return fail("RAM model materialization: " + error);
    if (failed(mlir::verify(*module))) return fail("RAM model boundary is invalid");
    llvm::SmallString<256> firPath(outputDir), annotationPath(outputDir);
    llvm::sys::path::append(firPath, "post-ram-model.fir");
    llvm::sys::path::append(annotationPath, "post-ram-model-all.json");
    std::error_code ec;
    llvm::raw_fd_ostream out(firPath, ec);
    if (ec || failed(exportFIRFile(*module, out, 16384, FIRVersion(1, 2, 0))))
      return fail("cannot export RAM model FIRRTL");
    if (failed(goldengate::emitAllAnnotations(circuit, annotationPath, error)))
      return fail("cannot export RAM model annotations: " + error);
    llvm::outs() << "Materialized " << implementation.getName() << " for " << argv[7]
                 << ": " << parameters.reads << " reads, " << parameters.writes << " writes, "
                 << parameters.addressWidth << " address bits, " << parameters.dataWidth << " data bits\n";
    return 0;
  }

  if (emitAsyncRAM) {
    FModuleOp selected;
    for (auto m : circuit.getOps<FModuleOp>()) if (m.getName() == argv[7]) selected = m;
    std::string error;
    goldengate::RAMModelParameters parameters;
    if (failed(goldengate::emitAsyncRAMModel(selected, parameters, error)))
      return fail("Async RAM model: " + error);
    if (failed(mlir::verify(*module))) return fail("Async RAM boundary is invalid");
    llvm::SmallString<256> firPath(outputDir), annotationPath(outputDir);
    llvm::sys::path::append(firPath, "post-async-ram.fir");
    llvm::sys::path::append(annotationPath, "post-async-ram-all.json");
    std::error_code ec;
    llvm::raw_fd_ostream out(firPath, ec);
    if (ec || failed(exportFIRFile(*module, out, 16384, FIRVersion(1, 2, 0))))
      return fail("cannot export async RAM FIRRTL");
    if (failed(goldengate::emitAllAnnotations(circuit, annotationPath, error)))
      return fail("cannot export async RAM annotations: " + error);
    llvm::outs() << "Emitted native async RAM " << argv[7] << ": " << parameters.reads
                 << " reads, " << parameters.writes << " writes, " << parameters.addressWidth
                 << " address bits, " << parameters.dataWidth << " data bits\n";
    return 0;
  }

  if (wrapRAMModel) {
    FModuleOp wrapper, implementation;
    for (auto m : circuit.getOps<FModuleOp>()) {
      if (m.getName() == argv[7]) wrapper = m;
      if (m.getName() == argv[8]) implementation = m;
    }
    std::string error;
    goldengate::RAMModelParameters parameters;
    if (failed(goldengate::wrapRAMModel(circuit, wrapper, implementation, parameters, error)))
      return fail("RAM model adapter: " + error);
    if (failed(mlir::verify(*module))) return fail("RAM adapter boundary is invalid");
    llvm::SmallString<256> firPath(outputDir), annotationPath(outputDir);
    llvm::sys::path::append(firPath, "post-ram-adapter.fir");
    llvm::sys::path::append(annotationPath, "post-ram-adapter-all.json");
    std::error_code ec;
    llvm::raw_fd_ostream out(firPath, ec);
    if (ec || failed(exportFIRFile(*module, out, 16384, FIRVersion(1, 2, 0))))
      return fail("cannot export RAM adapter FIRRTL");
    if (failed(goldengate::emitAllAnnotations(circuit, annotationPath, error)))
      return fail("cannot export RAM adapter annotations: " + error);
    llvm::outs() << "Wrapped " << argv[7] << " using " << argv[8] << ": "
                 << parameters.reads << " reads, " << parameters.writes << " writes, "
                 << parameters.addressWidth << " address bits, " << parameters.dataWidth
                 << " data bits\n";
    return 0;
  }

  if (updateBridgeClocks) {
    std::string error;
    if (mlir::failed(goldengate::analyzeChannelClocksAndUpdateBridges(
            circuit, error)))
      return fail("ChannelClockInfo/UpdateBridgeClockInfo: " + error);
    llvm::SmallString<256> annotationPath(outputDir);
    llvm::sys::path::append(annotationPath, "post-bridge-clocks-all.json");
    if (mlir::failed(goldengate::emitAllAnnotations(circuit, annotationPath,
                                                    error)))
      return fail("bridge clock annotation emission: " + error);
    llvm::outs() << "Resolved bridge clocks in " << annotationPath << '\n';
    return 0;
  }

  if (rewriteModelGraph) {
    std::string error;
    goldengate::FAMEModelGraphResult graph;
    if (failed(goldengate::rewriteFAMEModelGraph(circuit, graph, error, !graphBoundary)))
      return fail("generalized FAME model graph: " + error);
    if (failed(verify(*module))) return fail("FAME model graph produced invalid IR");
    auto stem = graphBoundary ? "post-fame-model-graph-boundary" : "post-fame-model-graph";
    llvm::SmallString<256> ir(outputDir), annos(outputDir), rtl(outputDir);
    llvm::sys::path::append(ir, std::string(stem) + ".mlir");
    llvm::sys::path::append(annos, std::string(stem) + "-all.json");
    llvm::sys::path::append(rtl, std::string(stem) + ".sv");
    auto ec = emitDebugSnapshot(module->getOperation(), ir, true);
    if (ec) return fail("cannot write FAME model graph: " + ec.message());
    if (failed(goldengate::emitAllAnnotations(circuit, annos, error)) ||
        failed(goldengate::emitSimulatorRTL(*module, firPath, rtl, error)))
      return fail("cannot emit FAME model graph: " + error);
    llvm::outs() << "Composed " << graph.definitions << " FAME definitions, "
                 << graph.instances << " instances and " << graph.clockDomains << " domains\n";
    return 0;
  }

  if (synthesizeNICLoopbackControl) {
    std::string header, peerMap, error;
    if (failed(goldengate::compileNICLoopbackControl(circuit, 32, header, peerMap, error)))
      return fail("NIC loopback shared control/CPU transport: " + error);
    llvm::SmallString<256> ir(outputDir), annos(outputDir), rtl(outputDir);
    llvm::sys::path::append(ir, "post-nic-loopback-control.mlir");
    llvm::sys::path::append(annos, "post-nic-loopback-control-all.json");
    llvm::sys::path::append(rtl, "post-nic-loopback-control.sv");
    auto ec = emitDebugSnapshot(module->getOperation(), ir, true);
    if (ec) return fail("cannot write NIC loopback control IR: " + ec.message());
    if (failed(goldengate::emitAllAnnotations(circuit, annos, error)) ||
        failed(goldengate::emitSimulatorRTL(*module, firPath, rtl, error)))
      return fail("cannot emit NIC loopback control: " + error);
    for (const auto &product : {
             std::make_pair("post-nic-loopback-control.h", &header),
             std::make_pair("post-nic-loopback-control.peer2peer.const.yaml", &peerMap)}) {
      llvm::SmallString<256> path(outputDir);
      llvm::sys::path::append(path, product.first);
      std::error_code writeError;
      llvm::raw_fd_ostream stream(path, writeError);
      if (writeError) return fail("cannot write NIC loopback collateral: " + writeError.message());
      stream << *product.second;
    }
    llvm::outs() << "Bound compile-time NIC loopback global control and buffered CPU transport\n";
    return 0;
  }

  if (addNICLoopbackTokens) {
    std::string error;
    if (failed(goldengate::addNICLoopbackTokenQueues(circuit, error)))
      return fail("NIC loopback token binding: " + error);
    if (circuit.getName() != "GGNICLoopbackTokenQueuesWrapper")
      return fail("NIC loopback diagnostic requires at least one NIC at the stream boundary");
    if (addNICLoopbackStreams &&
        failed(goldengate::addNICLoopbackCPUStreamQueues(circuit, error)))
      return fail("NIC loopback CPU stream allocation: " + error);
    if (addNICLoopbackControl &&
        (failed(goldengate::addNICLoopbackMMIOBank(circuit, error)) ||
         failed(goldengate::mapNICBridgeControl(circuit, 32, 12, error))))
      return fail("NIC loopback one-word F2 control binding: " + error);
    if (failed(verify(*module))) return fail("NIC loopback produced invalid IR");
    std::string header;
    if (addNICLoopbackStreams &&
        failed(goldengate::emitNICLoopbackHeader(circuit, header, error)))
      return fail("NIC compile-time loopback driver contract: " + error);
    llvm::SmallString<256> ir(outputDir), annos(outputDir), rtl(outputDir);
    llvm::sys::path::append(ir, "post-nic-loopback.mlir");
    llvm::sys::path::append(annos, "post-nic-loopback-all.json");
    llvm::sys::path::append(rtl, "post-nic-loopback.sv");
    auto ec = emitDebugSnapshot(module->getOperation(), ir, true);
    if (ec) return fail("cannot write NIC loopback IR: " + ec.message());
    if (failed(goldengate::emitAllAnnotations(circuit, annos, error)) ||
        failed(goldengate::emitSimulatorRTL(*module, firPath, rtl, error)))
      return fail("cannot emit NIC loopback boundary: " + error);
    if (addNICLoopbackStreams) {
      llvm::SmallString<256> path(outputDir);
      llvm::sys::path::append(path, "post-nic-loopback.h");
      std::error_code headerError;
      llvm::raw_fd_ostream stream(path, headerError);
      if (headerError) return fail("cannot write NIC loopback header: " + headerError.message());
      stream << header;
    }
    llvm::outs() << "Bound compile-time NIC loopback token queues and scheduler\n";
    return 0;
  }

  if (synthesizeInstrumentationControl) {
    std::string header, decoder, peerMap, error;
    goldengate::AutoCounterPipelineResult pipeline;
    auto compiled = synthesizeInstrumentationSourceControl
        ? goldengate::compileInstrumentationSourceToControl(
              circuit, {}, 32, 12, pipeline, header, decoder, peerMap, error)
        : goldengate::compileInstrumentationControl(
              circuit, 32, 12, header, decoder, peerMap, error);
    if (failed(compiled))
      return fail("mixed AutoCounter/Print control: " + error);
    if (failed(verify(*module))) return fail("instrumentation control produced invalid IR");
    llvm::SmallString<256> ir(outputDir), annos(outputDir), rtl(outputDir);
    llvm::sys::path::append(ir, "post-instrumentation-control.mlir");
    llvm::sys::path::append(annos, "post-instrumentation-control-all.json");
    llvm::sys::path::append(rtl, "post-instrumentation-control.sv");
    auto ec = emitDebugSnapshot(module->getOperation(), ir, true);
    if (ec) return fail("cannot write instrumentation control IR: " + ec.message());
    if (failed(goldengate::emitAllAnnotations(circuit, annos, error)) ||
        failed(goldengate::emitSimulatorRTL(*module, firPath, rtl, error)))
      return fail("cannot emit instrumentation control: " + error);
    for (const auto &product : {
             std::make_pair("post-instrumentation-control.h", &header),
             std::make_pair("print-bridge-decoders.h", &decoder),
             std::make_pair("post-instrumentation-control.peer2peer.const.yaml", &peerMap)}) {
      llvm::SmallString<256> path(outputDir);
      llvm::sys::path::append(path, product.first);
      std::error_code headerError;
      llvm::raw_fd_ostream stream(path, headerError);
      if (headerError) return fail("cannot write instrumentation collateral: " + headerError.message());
      stream << *product.second;
    }
    llvm::outs() << "Bound enabled AutoCounter/Print global control and CPU transport\n";
    return 0;
  }

  if (synthesizeAutoCounterCSV) {
    std::string error;
    // This explicit diagnostic consumes scalar LowerTypes/ExpandWhens output.
    // AutoCounter selection precedes retained-target checks in the SFC oracle:
    // excluded generated covers may contain unresolved targets. Full production
    // staging must select them before global normalization, not validate them
    // here as though they were live events.
    llvm::SmallVector<std::string> coverNames;
    llvm::SmallString<256> coverPath(outputDir);
    llvm::sys::path::append(coverPath, "autocounter-covermodules.txt");
    if (llvm::sys::fs::exists(coverPath)) {
      auto cover = llvm::MemoryBuffer::getFile(coverPath);
      if (!cover) return fail("cannot read AutoCounter cover modules");
      // Match scala.io.Source.getLines without trimming module spellings.
      llvm::StringRef remaining = cover.get()->getBuffer();
      while (!remaining.empty()) {
        auto end = remaining.find_first_of("\r\n");
        coverNames.push_back(remaining.take_front(end).str());
        if (end == llvm::StringRef::npos) break;
        bool cr = remaining[end] == '\r';
        remaining = remaining.drop_front(end + 1);
        if (cr) remaining.consume_front("\n");
      }
    }
    llvm::SmallVector<llvm::StringRef> coverRefs;
    for (const auto &name : coverNames) coverRefs.push_back(name);
    if (synthesizeAutoCounterCSVBindings) {
      goldengate::AutoCounterPipelineResult result;
      std::string header;
      auto compiled = synthesizeAutoCounterCSVControl ?
          goldengate::compileAutoCounterCSVToControl(
              circuit, coverRefs, 32, 12, result, header, error) :
          goldengate::compileAutoCounterCSVToBoundHosts(
              circuit, coverRefs, 32, 12, result, error);
      if (failed(compiled))
        return fail("enabled AutoCounter CSV pipeline: " + error);
      if (failed(verify(*module))) return fail("bound AutoCounter CSV pipeline produced invalid IR");
      llvm::SmallString<256> ir(outputDir), annos(outputDir), rtl(outputDir);
      std::string stem = synthesizeAutoCounterCSVControl ?
          "post-autocounter-csv-control" : "post-autocounter-csv-bindings";
      llvm::sys::path::append(ir, stem + ".mlir");
      llvm::sys::path::append(annos, stem + "-all.json");
      llvm::sys::path::append(rtl, stem + ".sv");
      auto ec = emitDebugSnapshot(module->getOperation(), ir, true);
      if (ec) return fail("cannot write bound AutoCounter CSV IR: " + ec.message());
      if (failed(goldengate::emitAllAnnotations(circuit, annos, error)) ||
          failed(goldengate::emitSimulatorRTL(*module, firPath, rtl, error)))
        return fail("cannot emit bound AutoCounter CSV pipeline: " + error);
      if (synthesizeAutoCounterCSVControl) {
        llvm::SmallString<256> path(outputDir);
        llvm::sys::path::append(path, stem + ".h");
        std::error_code headerError;
        llvm::raw_fd_ostream stream(path, headerError);
        if (headerError) return fail("cannot write AutoCounter control header: " + headerError.message());
        stream << header;
      }
      llvm::outs() << "Bound " << result.widgets << " enabled CSV widgets to "
                   << result.models.instances << " FAME model instances\n";
      return 0;
    }
    unsigned synthesized = 0;
    if (failed(goldengate::synthesizeEnabledAutoCounterCSV(
            circuit, coverRefs, synthesized, error)))
      return fail("enabled AutoCounter CSV synthesis: " + error);
    llvm::SmallVector<FModuleOp> csvHosts;
    if (synthesizeAutoCounterCSVHosts &&
        failed(goldengate::materializeAutoCounterBridgeHosts(
            circuit, 32, 12, csvHosts, error)))
      return fail("synthesized AutoCounter CSV host materialization: " + error);
    if (synthesizeAutoCounterCSVHosts && csvHosts.size() != synthesized)
      return fail("synthesized AutoCounter CSV host count differs from clock domains");
    if (failed(verify(*module))) return fail("AutoCounter CSV produced invalid FIRRTL IR");
    llvm::SmallString<256> ir(outputDir), annos(outputDir), rtl(outputDir);
    llvm::sys::path::append(ir, "post-autocounter-csv.mlir");
    llvm::sys::path::append(annos, "post-autocounter-csv-all.json");
    llvm::sys::path::append(rtl, "post-autocounter-csv.sv");
    auto ec = emitDebugSnapshot(module->getOperation(), ir, true);
    if (ec) return fail("cannot write AutoCounter CSV IR: " + ec.message());
    if (failed(goldengate::emitAllAnnotations(circuit, annos, error)) ||
        failed(goldengate::emitSimulatorRTL(*module, firPath, rtl, error)))
      return fail("cannot emit AutoCounter CSV boundary: " + error);
    // The source boundary and independently rooted hosts are emitted together.
    // Token binding/global allocation still require the FAME channel stage.
    for (auto [i, host] : llvm::enumerate(csvHosts)) {
      OwningOpRef<ModuleOp> hostIR = cast<ModuleOp>(module->clone());
      auto hostCircuit = *hostIR->getOps<CircuitOp>().begin();
      hostCircuit.setName(host.getName());
      llvm::SmallString<256> hostRTL(outputDir);
      llvm::sys::path::append(hostRTL, "post-autocounter-csv-host-" + std::to_string(i) + ".sv");
      if (failed(goldengate::emitSimulatorRTL(*hostIR, firPath, hostRTL, error)))
        return fail("synthesized AutoCounter CSV host RTL output: " + error);
    }
    llvm::outs() << "Synthesized " << synthesized << " AutoCounter CSV clock domains";
    if (synthesizeAutoCounterCSVHosts)
      llvm::outs() << " and " << csvHosts.size() << " ordered local F2 AXI hosts";
    llvm::outs() << '\n';
    return 0;
  }

  if (multiThreadFAME5Models || materializeAutoCounterHosts) {
    std::string error;
    // FAME5 consumes aggregate Decoupled bulk connects; LowerTypes here would
    // destroy the topology required by the unchanged SFC grouping contract.
    if (materializeAutoCounterHosts && !bindAutoCounterHosts &&
        failed(goldengate::normalizeFAMEInput(*module, circuit, error)))
      return fail("feature materialization normalization: " + error);
    unsigned groups = 0;
    llvm::SmallVector<FModuleOp> hosts;
    if (multiThreadFAME5Models) {
      if (failed(goldengate::multiThreadFAME5Models(circuit, groups, error,
              xilinxFAME5Models ? goldengate::FAME5ClockSemantics::XilinxBUFGCE :
                                  goldengate::FAME5ClockSemantics::Abstract)))
        return fail("MultiThreadFAME5Models: " + error);
    } else if (failed(goldengate::materializeAutoCounterBridgeHosts(
                   circuit, 32, 12, hosts, error)))
      return fail("AutoCounter host materialization: " + error);
    if (materializeAutoCounterHosts && hosts.empty())
      return fail("AutoCounter host diagnostic requires at least one retained constructor");
    if (bindAutoCounterHosts && failed(goldengate::bindAutoCounterBridgeHosts(circuit,hosts,error)))
      return fail("AutoCounter host token binding: " + error);
    std::string controlHeader;
    if (bindAutoCounterControl) {
      llvm::SmallVector<goldengate::ControlMMIOWidget> widgets;
      llvm::SmallVector<goldengate::ControlMMIORegion> regions;
      if (failed(goldengate::deriveAutoCounterControlMMIOCatalog(circuit, hosts, widgets, error)) ||
          failed(goldengate::allocateControlMMIORegions(32, widgets, regions, error)) ||
          failed(goldengate::assembleAutoCounterControl(circuit, hosts, regions, controlHeader, error)))
        return fail("AutoCounter global control: " + error);
    }
    if (failed(mlir::verify(*module)))
      return fail("feature materialization produced invalid FIRRTL IR");
    auto stem = multiThreadFAME5Models ? "post-fame5-models" :
        bindAutoCounterControl ? "post-autocounter-control" :
        bindAutoCounterHosts ? "post-autocounter-bindings" : "post-autocounter-hosts";
    llvm::SmallString<256> irPath(outputDir), annotationPath(outputDir), rtlPath(outputDir);
    llvm::sys::path::append(irPath, std::string(stem) + ".mlir");
    llvm::sys::path::append(annotationPath, std::string(stem) + "-all.json");
    llvm::sys::path::append(rtlPath, std::string(stem) + ".sv");
    auto ec = emitDebugSnapshot(module->getOperation(), irPath, true);
    if (ec) return fail("cannot write feature MLIR: " + ec.message());
    if (failed(goldengate::emitAllAnnotations(circuit, annotationPath, error)))
      return fail("feature annotation output: " + error);
    if (bindAutoCounterControl) {
      llvm::SmallString<256> path(outputDir);
      llvm::sys::path::append(path, std::string(stem) + ".h");
      std::error_code headerError;
      llvm::raw_fd_ostream stream(path, headerError);
      if (headerError) return fail("cannot write AutoCounter control header: " + headerError.message());
      stream << controlHeader;
    }
    if (multiThreadFAME5Models || bindAutoCounterHosts) {
      if (failed(goldengate::emitSimulatorRTL(*module, firPath, rtlPath, error)))
        return fail("bound feature RTL output: " + error);
    } else {
      // Constructor materialization does not yet bind these hosts into the
      // target. Root a separate diagnostic circuit at each returned widget so
      // lowering cannot silently discard its state as an unused helper.
      for (auto [i, host] : llvm::enumerate(hosts)) {
        OwningOpRef<ModuleOp> hostIR = cast<ModuleOp>(module->clone());
        auto hostCircuit = *hostIR->getOps<CircuitOp>().begin();
        hostCircuit.setName(host.getName());
        llvm::SmallString<256> hostRTL(outputDir);
        llvm::sys::path::append(hostRTL, std::string(stem) + "-" + std::to_string(i) + ".sv");
        if (failed(goldengate::emitSimulatorRTL(*hostIR, firPath, hostRTL, error)))
          return fail("AutoCounter widget RTL output: " + error);
      }
    }
    llvm::outs() << "Materialized " << (multiThreadFAME5Models ? groups : hosts.size())
                 << " feature modules in " << (multiThreadFAME5Models ? rtlPath : irPath) << '\n';
    return 0;
  }

  if (threadFAME5Registers || threadFAME5Memories) {
    unsigned threads = 0;
    if (llvm::StringRef(argv[8]).getAsInteger(10, threads) || threads < 2)
      return fail("FAME5 state threading requires at least two threads");
    std::string error;
    if (failed(goldengate::normalizeFAMEInput(*module, circuit, error)))
      return fail("FAME5 state normalization: " + error);
    FModuleOp selected;
    for (auto m : circuit.getOps<FModuleOp>())
      if (m.getName() == argv[7]) selected = m;
    Value index;
    if (selected)
      for (unsigned p = 0; p < selected.getNumPorts(); ++p)
        if (selected.getPortName(p) == argv[9]) index = selected.getArgument(p);
    if (!selected || !index)
      return fail("FAME5 state module or thread-index port not found");
    auto result = threadFAME5Registers
        ? goldengate::threadFAME5Registers(selected, threads, index, error)
        : goldengate::threadFAME5Memories(selected, threads, index, error);
    if (failed(result))
      return fail("FAME5 state: " + error);
    if (failed(mlir::verify(*module)))
      return fail("FAME5 state produced invalid FIRRTL IR");
    llvm::SmallString<256> irPath(outputDir), annotationPath(outputDir), rtlPath(outputDir);
    auto stem = threadFAME5Registers ? "post-fame5-registers" : "post-fame5-memories";
    llvm::sys::path::append(irPath, std::string(stem) + ".mlir");
    llvm::sys::path::append(annotationPath, std::string(stem) + "-all.json");
    llvm::sys::path::append(rtlPath, std::string(stem) + ".sv");
    std::error_code ec = emitDebugSnapshot(module->getOperation(), irPath, true);
    if (ec) return fail("cannot write FAME5 state MLIR: " + ec.message());
    if (failed(goldengate::emitAllAnnotations(circuit, annotationPath, error)) ||
        failed(goldengate::emitSimulatorRTL(*module, firPath, rtlPath, error)))
      return fail("FAME5 state output: " + error);
    llvm::outs() << "Banked " << (threadFAME5Registers ? "register" : "memory")
                 << " state for " << threads << " threads in " << rtlPath
                 << "; caller retains scheduling and grouping responsibility\n";
    return 0;
  }

  if (labelMultiThreaded) {
    std::string error;
    bool enabled = llvm::StringRef(argv[6]).ends_with("=on");
    if (mlir::failed(goldengate::labelMultiThreadedInstances(circuit,
                                                              enabled, error)))
      return fail("LabelMultiThreadedInstances: " + error);
    llvm::SmallString<256> annotationPath(outputDir);
    llvm::sys::path::append(annotationPath,
                            "post-label-multithreaded-all.json");
    if (mlir::failed(goldengate::emitAllAnnotations(circuit, annotationPath,
                                                    error)))
      return fail("LabelMultiThreadedInstances annotation emission: " + error);
    llvm::outs() << "Labeled multithreaded model annotations in "
                 << annotationPath << '\n';
    return 0;
  }

  if (wrapTop) {
    std::string error;
    if (mlir::failed(goldengate::wrapTop(circuit, error)))
      return fail("WrapTop: " + error);
    if (mlir::failed(mlir::verify(*module)))
      return fail("WrapTop produced invalid FIRRTL IR");
    llvm::SmallString<256> firPath(outputDir), annotationPath(outputDir);
    llvm::sys::path::append(firPath, "post-wrap-top.fir");
    llvm::sys::path::append(annotationPath, "post-wrap-top-all.json");
    std::error_code writeError;
    llvm::raw_fd_ostream firOut(firPath, writeError);
    if (writeError)
      return fail("cannot write wrapped FIRRTL: " + writeError.message());
    if (mlir::failed(exportFIRFile(*module, firOut, std::nullopt,
                                  exportFIRVersion)))
      return fail("cannot export wrapped FIRRTL");
    if (mlir::failed(goldengate::emitAllAnnotations(circuit, annotationPath,
                                                    error)))
      return fail("WrapTop annotation emission: " + error);
    llvm::outs() << "Wrapped top in " << firPath << '\n';
    return 0;
  }

  if (extractModels)
    return extractModelBoundary();

  if (promotePassthrough) {
    if (mlir::failed(mlir::verify(*module)))
      return fail("invalid FIRRTL IR before PromotePassthroughConnections");
    std::string error;
    unsigned promoted = 0;
    if (mlir::failed(goldengate::promotePassthroughConnections(
            circuit, promoted, error)))
      return fail("PromotePassthroughConnections: " + error);
    if (mlir::failed(mlir::verify(*module)))
      return fail("PromotePassthroughConnections produced invalid FIRRTL IR");
    llvm::SmallString<256> firPath(outputDir), annotationPath(outputDir);
    llvm::sys::path::append(firPath, "post-promote-passthrough.fir");
    llvm::sys::path::append(annotationPath, "post-promote-passthrough.json");
    std::error_code writeError;
    llvm::raw_fd_ostream firOut(firPath, writeError);
    if (writeError)
      return fail("cannot write passthrough FIRRTL: " + writeError.message());
    if (mlir::failed(exportFIRFile(*module, firOut, std::nullopt,
                                  exportFIRVersion)))
      return fail("cannot export passthrough FIRRTL");
    if (mlir::failed(goldengate::emitFAMEAnnotations(circuit, annotationPath,
                                                     error)))
      return fail("passthrough annotation emission: " + error);
    llvm::outs() << "Promoted " << promoted << " passthrough connections in "
                 << firPath << '\n';
    return 0;
  }

  if (applyFAMEDefaults) {
    std::string error;
    if (mlir::failed(goldengate::addFAMEDefaults(circuit, error)))
      return fail("FAMEDefaults: " + error);
    if (mlir::failed(mlir::verify(*module)))
      return fail("FAMEDefaults produced invalid FIRRTL IR");
    llvm::SmallString<256> firPath(outputDir), annotationPath(outputDir);
    llvm::sys::path::append(firPath, "post-fame-defaults.fir");
    llvm::sys::path::append(annotationPath, "post-fame-defaults.json");
    std::error_code writeError;
    llvm::raw_fd_ostream firOut(firPath, writeError);
    if (writeError)
      return fail("cannot write FAMEDefaults FIRRTL: " + writeError.message());
    if (mlir::failed(exportFIRFile(*module, firOut, std::nullopt,
                                  exportFIRVersion)))
      return fail("cannot export FAMEDefaults FIRRTL");
    if (mlir::failed(goldengate::emitFAMEAnnotations(circuit, annotationPath,
                                                     error)))
      return fail("FAMEDefaults annotation emission: " + error);
    llvm::outs() << "Applied CIRCT FAMEDefaults to " << firPath << '\n';
    return 0;
  }

  if (inferDefaultClocks) {
    std::string error;
    if (mlir::failed(goldengate::findDefaultClocks(circuit, error)))
      return fail("FindDefaultClocks: " + error);
    llvm::SmallString<256> path(outputDir);
    llvm::sys::path::append(path, "post-find-default-clocks.json");
    if (mlir::failed(goldengate::emitFAMEAnnotations(circuit, path, error)))
      return fail("FindDefaultClocks annotation emission: " + error);
    llvm::outs() << "Inferred CIRCT model clocks in " << path << '\n';
    return 0;
  }

  if (exciseChannels) {
    std::string error;
    if (mlir::failed(goldengate::exciseChannels(circuit, error)))
      return fail("ChannelExcision: " + error);
    if (mlir::failed(mlir::verify(*module)))
      return fail("ChannelExcision produced invalid FIRRTL IR");
    llvm::SmallString<256> firPath(outputDir), annotationPath(outputDir);
    llvm::sys::path::append(firPath, "post-channel-excision.fir");
    llvm::sys::path::append(annotationPath, "post-channel-excision.json");
    std::error_code writeError;
    llvm::raw_fd_ostream firOut(firPath, writeError);
    if (writeError)
      return fail("cannot write ChannelExcision FIRRTL: " + writeError.message());
    if (mlir::failed(exportFIRFile(*module, firOut, std::nullopt,
                                  exportFIRVersion)))
      return fail("cannot export ChannelExcision FIRRTL");
    if (mlir::failed(goldengate::emitFAMEAnnotations(circuit, annotationPath,
                                                     error)))
      return fail("ChannelExcision annotation emission: " + error);
    llvm::outs() << "Excised CIRCT channels into " << firPath << '\n';
    return 0;
  }

  if (inferModelPorts) {
    std::string error;
    if (mlir::failed(goldengate::inferModelPorts(circuit, error)))
      return fail("InferModelPorts: " + error);
    if (mlir::failed(mlir::verify(*module)))
      return fail("InferModelPorts produced invalid FIRRTL IR");
    llvm::SmallString<256> firPath(outputDir), annotationPath(outputDir);
    llvm::sys::path::append(firPath, "post-infer-model-ports.fir");
    llvm::sys::path::append(annotationPath, "post-infer-model-ports.json");
    std::error_code writeError;
    llvm::raw_fd_ostream firOut(firPath, writeError);
    if (writeError)
      return fail("cannot write InferModelPorts FIRRTL: " + writeError.message());
    if (mlir::failed(exportFIRFile(*module, firOut, std::nullopt,
                                  exportFIRVersion)))
      return fail("cannot export InferModelPorts FIRRTL");
    if (mlir::failed(goldengate::emitFAMEAnnotations(circuit, annotationPath,
                                                     error)))
      return fail("InferModelPorts annotation emission: " + error);
    llvm::outs() << "Inferred CIRCT model ports into " << firPath << '\n';
    return 0;
  }

  if (promoteGroundBridges || promoteAggregateBridges) {
    std::string error;
    if (mlir::failed(goldengate::promoteBridgePorts(
            circuit, error, promoteAggregateBridges)))
      return fail("BridgePromotion: " + error);
    if (mlir::failed(mlir::verify(*module)))
      return fail("BridgePromotion produced invalid FIRRTL IR");
    llvm::SmallString<256> firPath(outputDir);
    llvm::sys::path::append(firPath, promoteAggregateBridges
                                        ? "post-aggregate-bridge-promotion.fir"
                                        : "post-ground-bridge-promotion.fir");
    std::error_code writeError;
    llvm::raw_fd_ostream firOut(firPath, writeError);
    if (writeError)
      return fail("cannot write BridgePromotion FIRRTL: " +
                  writeError.message());
    if (mlir::failed(exportFIRFile(*module, firOut, std::nullopt,
                                  exportFIRVersion)))
      return fail("cannot export BridgePromotion FIRRTL");
    if (promoteAggregateBridges) {
      llvm::SmallString<256> annotationPath(outputDir);
      llvm::sys::path::append(annotationPath,
                              "post-aggregate-bridge-promotion.json");
      // Subsequent Golden Gate passes consume non-FAME annotations too (for
      // example FirrtlMemModelAnnotation). Preserve the complete annotation
      // state at this FIRRTL handoff boundary.
      if (mlir::failed(goldengate::emitAllAnnotations(circuit, annotationPath,
                                                     error)))
        return fail("cannot export BridgePromotion annotations: " + error);
    }
    llvm::outs() << "Promoted CIRCT bridge ports into " << firPath << '\n';
    return 0;
  }

  std::string bridgeError;
  auto bridges = goldengate::analyzeBridgeInstances(circuit, bridgeError);
  if (!bridges)
    return fail("invalid bridge hierarchy: " + bridgeError);
  llvm::json::Array bridgeInstances;
  for (const auto &bridge : *bridges) {
    auto bridgeModule = bridge.module;
    llvm::json::Array path, channelNames, topChannelNames;
    for (const auto &part : bridge.path)
      path.push_back(part);
    for (const auto &name : bridge.channelNames) {
      channelNames.push_back(name);
      if (bridge.path.size() == 1)
        topChannelNames.push_back(bridge.path.front() + "_" + name);
    }
    bridgeInstances.push_back(llvm::json::Object{
        {"path", std::move(path)},
        {"module", bridgeModule.getModuleName().str()},
        {"widget_class", bridge.widgetClass},
        {"channel_names", std::move(channelNames)},
        {"top_channel_names", std::move(topChannelNames)}});
  }

  std::string hierarchyError;
  auto hierarchy = goldengate::analyzeTopHierarchy(circuit, hierarchyError);
  if (!hierarchy)
    return fail("invalid top hierarchy: " + hierarchyError);
  llvm::json::Array topConnections;
  for (auto connection : hierarchy->connections)
    topConnections.push_back(llvm::json::Object{
        {"top_port", hierarchy->top.getPortName(connection.topPort).str()},
        {"instance", connection.instance.getName().str()},
        {"module", connection.instance.getModuleName().str()},
        {"instance_port", connection.instance.getPortNameStr(connection.instancePort).str()}});

  // InferModelPorts describes channels on module ports. Resolve those SFC
  // targets once, then keep CIRCT module operations and port indices as the
  // identities used by the later channel and FAME analyses.
  llvm::json::Array channelPorts, channelConnections, transformedModules;
  llvm::SmallVector<goldengate::GGChannelConnection, 0> analyzedChannels;
  llvm::SmallVector<goldengate::ModelPortGroup> modelPortGroups;
  llvm::SmallVector<FModuleLike> transformedModelOps;
  auto portName = [](const goldengate::GGTarget &target) {
    auto module = target.module;
    return module.getPortName(*target.port).str();
  };
  for (auto attr : rawAnnotations) {
    Annotation annotation(attr);
    if (annotation.isClass(goldengate::AnnotationClasses::ChannelConnection)) {
      std::string error;
      auto connection = goldengate::analyzeChannelConnection(circuit, annotation,
                                                             error);
      if (!connection)
        return fail("invalid channel connection: " + error);
      llvm::json::Array sources, sinks, targetClocks;
      llvm::json::Object handshake;
      for (const auto &target : connection->sources)
        sources.push_back(portName(target));
      for (const auto &target : connection->sinks)
        sinks.push_back(portName(target));
      for (const auto &[field, target] : connection->handshake)
        handshake[field] = portName(target);
      for (const auto &clock : connection->targetClocks)
        targetClocks.push_back(llvm::json::Object{
            {"name", clock.name}, {"multiplier", clock.multiplier},
            {"divisor", clock.divisor}, {"mfmr", clock.mfmr}});
      const char *kind = nullptr;
      switch (connection->kind) {
      case goldengate::ChannelKind::Pipe: kind = "pipe"; break;
      case goldengate::ChannelKind::DecoupledForward: kind = "decoupled_forward"; break;
      case goldengate::ChannelKind::DecoupledReverse: kind = "decoupled_reverse"; break;
      case goldengate::ChannelKind::TargetClock: kind = "target_clock"; break;
      }
      channelConnections.push_back(llvm::json::Object{
          {"name", connection->name}, {"kind", kind},
          {"clock_port", connection->clock ? llvm::json::Value(portName(*connection->clock))
                                           : llvm::json::Value(nullptr)},
          {"sources", std::move(sources)}, {"sinks", std::move(sinks)},
          {"handshake", std::move(handshake)},
          {"latency", connection->latency ? llvm::json::Value(*connection->latency)
                                            : llvm::json::Value(nullptr)},
          {"target_clocks", std::move(targetClocks)}});
      analyzedChannels.push_back(std::move(*connection));
      continue;
    }
    if (annotation.isClass(goldengate::AnnotationClasses::FAMETransform)) {
      auto target = annotation.getMember<mlir::StringAttr>("target");
      if (!target)
        return fail("FAMETransformAnnotation has no target");
      std::string error;
      auto resolved = goldengate::resolveAnnotationTarget(
          circuit, target.getValue(), error);
      if (!resolved || resolved->port)
        return fail("invalid FAME transform module target: " + error);
      transformedModules.push_back(resolved->module.getModuleName().str());
      transformedModelOps.push_back(resolved->module);
      continue;
    }
    if (!annotation.isClass(goldengate::AnnotationClasses::ChannelPorts))
      continue;
    std::string error;
    auto group = goldengate::analyzeModelPortGroup(circuit, annotation, error);
    if (!group)
      return fail("invalid model channel ports: " + error);
    llvm::json::Array portNames;
    for (unsigned port : group->ports)
      portNames.push_back(group->module.getPortName(port).str());

    llvm::json::Value clockPort(nullptr);
    if (group->clockPort)
      clockPort = group->module.getPortName(*group->clockPort).str();
    channelPorts.push_back(llvm::json::Object{
        {"name", group->name},
        {"module", group->module.getModuleName().str()},
        {"direction", group->direction == Direction::In ? "input" : "output"},
        {"clock_port", std::move(clockPort)},
        {"ports", std::move(portNames)}});
    modelPortGroups.push_back(std::move(*group));
  }

  std::string channelPairError;
  if (!goldengate::validateDecoupledChannelPairs(analyzedChannels,
                                                  channelPairError))
    return fail("invalid decoupled channel pair: " + channelPairError);

  llvm::json::Array modelChannelBindings;
  llvm::SmallVector<goldengate::ModelChannelBinding> typedBindings;
  for (const auto &channel : analyzedChannels) {
    std::string error;
    auto bindings = goldengate::bindChannelToModels(
        channel, *hierarchy, modelPortGroups, error);
    if (!bindings)
      return fail("invalid model channel binding: " + error);
    for (auto &binding : *bindings) {
      llvm::json::Array ports;
      auto modelModule = binding.portGroup->module;
      for (unsigned port : binding.instancePorts)
        ports.push_back(modelModule.getPortName(port).str());
      modelChannelBindings.push_back(llvm::json::Object{
          {"global_name", binding.globalName},
          {"local_name", binding.portGroup->name},
          {"model_instance", binding.instance.getName().str()},
          {"model_module", modelModule.getModuleName().str()},
          {"direction", binding.portGroup->direction == Direction::In
                            ? "input" : "output"},
          {"model_clock_port", binding.portGroup->clockPort
                                   ? llvm::json::Value(modelModule.getPortName(
                                           *binding.portGroup->clockPort).str())
                                   : llvm::json::Value(nullptr)},
          {"ports", std::move(ports)}});
      typedBindings.push_back(binding);
    }
  }

  std::string fameError;
  auto famePlan = goldengate::analyzeFAMEPorts(
      *hierarchy, typedBindings, analyzedChannels, transformedModelOps, fameError);
  if (!famePlan)
    return fail("invalid FAME top port plan: " + fameError);
  if (rewriteOutputChannel) {
    llvm::StringRef name(argv[7]);
    auto requested = llvm::find_if(typedBindings, [&](const auto &binding) {
      return binding.globalName == name &&
             binding.portGroup->direction == Direction::Out;
    });
    auto selected = llvm::find_if(famePlan->sources, [&](const auto &port) {
      return requested != typedBindings.end() &&
             port.binding->instance == requested->instance &&
             port.binding->portGroup == requested->portGroup;
    });
    if (name.empty() || selected == famePlan->sources.end())
      return fail("FAME output channel is missing: " + name.str());
    const auto &binding = *selected->binding;
    unsigned branchCount = llvm::count_if(typedBindings, [&](const auto &entry) {
      return entry.instance == binding.instance && entry.portGroup == binding.portGroup;
    });
    if (binding.instancePorts.empty())
      return fail("FAME output channel has no model ports");
    auto model = binding.portGroup->module;
    struct TargetRename {
      std::string oldTop, newTop, oldModel, newModel;
    };
    llvm::SmallVector<TargetRename> renames;
    auto removeCommonPrefix = [](llvm::StringRef portName,
                                 llvm::StringRef channelName) {
      while (!portName.empty() && !channelName.empty() &&
             portName.front() == channelName.front()) {
        portName = portName.drop_front();
        channelName = channelName.drop_front();
      }
      return portName;
    };
    for (unsigned modelPort : binding.instancePorts) {
      std::set<unsigned> topPorts;
      for (const auto &connection : hierarchy->connections)
        if (connection.instance == binding.instance &&
            connection.instancePort == modelPort) {
          topPorts.insert(connection.topPort);
        }
      if (topPorts.empty())
        return fail("FAME output channel has no top port");
      bool firstAlias = true;
      for (unsigned topPort : topPorts) {
        auto oldTopName = hierarchy->top.getPortName(topPort);
        auto oldModelName = model.getPortName(modelPort);
        std::string topSuffix, modelSuffix;
        if (binding.instancePorts.size() > 1) {
          auto field = goldengate::getFAMEOutputAliasField(
              *hierarchy, *selected, modelPort, topPort, fameError);
          if (!field) return fail("FAME output alias: " + fameError);
          topSuffix = "." + *field;
          modelSuffix = ("." + removeCommonPrefix(
                                   oldModelName, binding.portGroup->name)).str();
        }
        std::string topPrefix = "~" + circuit.getName().str() + "|" +
                                hierarchy->top.getName().str() + ">";
        std::string modelPrefix = "~" + circuit.getName().str() + "|" +
                                  model.getModuleName().str() + ">";
        renames.push_back({topPrefix + oldTopName.str(),
                           topPrefix + selected->portName + ".bits" + topSuffix,
                           firstAlias ? modelPrefix + oldModelName.str() : std::string(),
                           modelPrefix + binding.portGroup->name +
                               "_source.bits" + modelSuffix});
        firstAlias = false;
      }
    }
    std::string rewriteError;
    if (mlir::failed(goldengate::rewriteFAMEOutputChannel(
            *hierarchy, *selected, rewriteError)))
      return fail("FAME output channel rewrite: " + rewriteError);
    for (const auto &rename : renames)
      if (failed(goldengate::transferFAMEPortDebugTargets(
              circuit, rename.oldTop, rename.newTop, rewriteError)) ||
          (!rename.oldModel.empty() && failed(goldengate::transferFAMEPortDebugTargets(
              circuit, rename.oldModel, rename.newModel, rewriteError))))
        return fail("FAME output debug target transfer: " + rewriteError);
    llvm::SmallVector<mlir::Attribute> annotations;
    unsigned topTargets = 0, modelTargets = 0;
    for (auto attr : circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations")) {
      Annotation annotation(attr);
      auto localName = annotation.getMember<mlir::StringAttr>("localName");
      auto rename = [&](llvm::StringRef member, llvm::StringRef from,
                        llvm::StringRef to) {
        auto entries = annotation.getMember<mlir::ArrayAttr>(member);
        if (!entries)
          return 0u;
        llvm::SmallVector<mlir::Attribute> updated;
        unsigned changed = 0;
        for (auto entry : entries) {
          if (auto value = mlir::dyn_cast<mlir::StringAttr>(entry);
              value && value.getValue() == from) {
            updated.push_back(mlir::StringAttr::get(&context, to));
            ++changed;
          } else {
            updated.push_back(entry);
          }
        }
        if (changed)
          annotation.setMember(member, mlir::ArrayAttr::get(&context, updated));
        return changed;
      };
      if (annotation.isClass(goldengate::AnnotationClasses::ChannelConnection))
        for (const auto &entry : renames)
          topTargets += rename("sources", entry.oldTop, entry.newTop);
      // SFC's RenameMap also updates handshake cross references.
      if (annotation.isClass(goldengate::AnnotationClasses::ChannelConnection))
        if (auto info = annotation.getMember<mlir::DictionaryAttr>("channelInfo")) {
          mlir::NamedAttrList updated(info);
          for (const auto &entry : renames)
            for (llvm::StringRef field : {"readySource", "validSource"})
              if (auto value = info.getAs<mlir::StringAttr>(field);
                  value && value.getValue() == entry.oldTop)
                updated.set(field,
                            mlir::StringAttr::get(&context, entry.newTop));
          annotation.setMember("channelInfo", updated.getDictionary(&context));
        }
      if (annotation.isClass(goldengate::AnnotationClasses::ChannelPorts) &&
          localName && localName.getValue() == binding.portGroup->name)
        for (const auto &entry : renames)
          modelTargets += rename("ports", entry.oldModel, entry.newModel);
      annotations.push_back(annotation.getAttr());
    }
    if (topTargets != binding.instancePorts.size() * branchCount ||
        modelTargets != binding.instancePorts.size())
      return fail("FAME output channel annotation targets were not unique");
    circuit->setAttr("rawAnnotations", mlir::ArrayAttr::get(&context, annotations));
    if (mlir::failed(mlir::verify(*module)))
      return fail("FAME output channel rewrite produced invalid FIRRTL IR");
    llvm::SmallString<256> rewrittenPath(outputDir);
    llvm::sys::path::append(rewrittenPath, "output-channel.mlir");
    std::error_code writeError;
    llvm::raw_fd_ostream out(rewrittenPath, writeError);
    if (writeError)
      return fail("cannot write FAME output channel MLIR: " +
                  writeError.message());
    module->print(out);
    out << '\n';
    llvm::outs() << "Rewrote FAME output channel " << name << " in "
                 << rewrittenPath << '\n';
    return 0;
  }
  if (rewriteInputChannel || rewriteInputsWithOutput) {
    // transformTop keeps non-stale ports before newly decoupled channels.
    // Capture their original order before the channel/host-port rewrites and
    // grouping mutate port indices and interleave inputs with outputs.
    llvm::SmallVector<std::string> retainedTopPortNames;
    for (unsigned i = 0; i < hierarchy->top.getNumPorts(); ++i)
      if (!llvm::is_contained(famePlan->staleTopPorts, i))
        retainedTopPortNames.push_back(hierarchy->top.getPortName(i).str());
    llvm::SmallVector<llvm::StringRef> requestedNames;
    if (rewriteInputsWithOutput || llvm::StringRef(argv[7]) == "all") {
      // Preserve FAME's channel order when creating ports and fired state,
      // and leave the target clock token to its own rewrite.
      auto targetClock = llvm::find_if(analyzedChannels, [](const auto &channel) {
        return channel.kind == goldengate::ChannelKind::TargetClock;
      });
      if (targetClock == analyzedChannels.end())
        return fail("FAME input channels have no target clock channel");
      for (const auto &port : famePlan->sinks)
        if (!port.binding->instancePorts.empty() &&
            port.binding->globalName != targetClock->name)
          requestedNames.push_back(port.binding->globalName);
    } else {
      llvm::StringRef(argv[7]).split(requestedNames, ',', -1, true);
    }
    if (requestedNames.empty())
      return fail("no FAME data input channels were selected");
    llvm::SmallVector<const goldengate::FAMETopChannelPort *> selectedPorts;
    std::set<std::string> seenNames;
    for (llvm::StringRef name : requestedNames) {
      if (name.empty() || !seenNames.insert(name.str()).second)
        return fail("FAME input channel names must be nonempty and unique");
      auto selected = llvm::find_if(famePlan->sinks, [&](const auto &port) {
        return port.binding->globalName == name;
      });
      if (selected == famePlan->sinks.end())
        return fail("FAME input channel is missing: " + name.str());
      if (selected->binding->instancePorts.empty())
        return fail("FAME input channel has no model ports: " + name.str());
      selectedPorts.push_back(&*selected);
    }
    auto oldModel = selectedPorts.front()->binding->portGroup->module;
    // Use the complete annotation graph, including output channels that are
    // outside this partial rewrite, to identify SFC's unusedOutputsAsWires.
    std::set<unsigned> channelOutputPorts;
    for (const auto &group : modelPortGroups)
      if (group.module == oldModel && group.direction == Direction::Out)
        channelOutputPorts.insert(group.ports.begin(), group.ports.end());
    llvm::SmallVector<std::string> unusedOutputNames;
    for (unsigned i = 0; i < oldModel.getNumPorts(); ++i)
      if (oldModel.getPortDirection(i) == Direction::Out &&
          !mlir::isa<ClockType>(oldModel.getPorts()[i].type) &&
          !channelOutputPorts.count(i))
        unusedOutputNames.push_back(oldModel.getPortName(i).str());
    auto firstInstance = selectedPorts.front()->binding->instance;
    std::string modelInstanceName = firstInstance.getName().str();
    struct SelectedOutput {
      const goldengate::FAMETopChannelPort *port;
      llvm::SmallVector<std::string> modelPortNames;
      goldengate::LocalChannelDependency dependency;
    };
    llvm::SmallVector<SelectedOutput> selectedOutputs;
    if (rewriteInputsWithOutput) {
      llvm::SmallVector<llvm::StringRef> outputNames;
      if (llvm::StringRef(argv[7]) == "all") {
        // Keep the output channel order from the model/channel analysis,
        // matching the sequence used by Scala's FAME module transformer.
        for (const auto &port : famePlan->sources)
          if (port.binding->portGroup->module == oldModel &&
              port.binding->instance == firstInstance) {
            if (port.binding->instancePorts.empty())
              return fail("FAME output channel has no model ports: " +
                          port.binding->globalName);
            outputNames.push_back(port.binding->globalName);
          }
      } else {
        llvm::StringRef(argv[7]).split(outputNames, ',', -1, true);
      }
      if (outputNames.empty())
        return fail("FAME model has no output channels");
      std::set<std::string> seenOutputs;
      auto model = mlir::dyn_cast<FModuleOp>(oldModel.getOperation());
      auto dependencies = goldengate::analyzeLocalChannelDependencies(
          model, typedBindings);
      for (llvm::StringRef name : outputNames) {
        if (name.empty() || !seenOutputs.insert(name.str()).second)
          return fail("FAME output names must be nonempty and unique");
        auto found = llvm::find_if(famePlan->sources, [&](const auto &port) {
          return port.binding->globalName == name;
        });
        if (found == famePlan->sources.end() ||
            found->binding->instancePorts.empty() ||
            found->binding->portGroup->module != oldModel ||
            found->binding->instance != firstInstance)
          return fail("selected FAME output is not on the input model: " +
                      name.str());
        auto dependency = llvm::find_if(dependencies, [&](const auto &entry) {
          return entry.outputChannel == found->binding->portGroup->name;
        });
        if (dependency == dependencies.end() ||
            !dependency->unresolvedPorts.empty() ||
            !dependency->unresolvedCauses.empty())
          return fail("selected FAME output has unresolved input dependencies: " +
                      name.str());
        SelectedOutput selected{&*found, {}, *dependency};
        for (unsigned modelPort : found->binding->instancePorts)
          selected.modelPortNames.push_back(
              oldModel.getPortName(modelPort).str());
        selectedOutputs.push_back(std::move(selected));
      }
    }
    for (const auto *selected : selectedPorts) {
      auto candidateInstance = selected->binding->instance;
      if (selected->binding->portGroup->module != oldModel ||
          candidateInstance.getName() != modelInstanceName)
        return fail("FAME input channels must belong to one model instance");
    }
    std::map<std::string, llvm::SmallVector<std::string>> originalPortNames;
    for (const auto *selected : selectedPorts)
      for (unsigned port : selected->binding->instancePorts)
        originalPortNames[selected->binding->globalName].push_back(
            oldModel.getPortName(port).str());
    auto targetClock = llvm::find_if(analyzedChannels, [](const auto &channel) {
      return channel.kind == goldengate::ChannelKind::TargetClock;
    });
    if (targetClock == analyzedChannels.end())
      return fail("FAME input channel has no target clock channel");
    for (const auto *selected : selectedPorts)
      if (selected->binding->globalName == targetClock->name)
        return fail("target clock channel is not a data input channel");
    auto clockPort = llvm::find_if(famePlan->sinks, [&](const auto &port) {
      return port.binding->globalName == targetClock->name &&
             port.binding->portGroup->module == oldModel;
    });
    if (clockPort == famePlan->sinks.end() ||
        clockPort->binding->instancePorts.size() != 1)
      return fail("FAME input channel has no single model clock token");
    std::string clockGlobalName = targetClock->name;
    std::string clockLocalName = clockPort->binding->portGroup->name;
    std::string clockModelPortName = oldModel.getPortName(
        clockPort->binding->instancePorts.front()).str();
    std::string clockTopPortName;
    for (const auto &connection : hierarchy->connections)
      if (connection.instance == clockPort->binding->instance &&
          connection.instancePort == clockPort->binding->instancePorts.front())
        clockTopPortName = hierarchy->top.getPortName(connection.topPort).str();
    if (clockTopPortName.empty())
      return fail("FAME input channel has no old top clock port");
    auto clockInstance = clockPort->binding->instance;
    std::string clockInstanceName = clockInstance.getName().str();
    std::string clockTopChannelName = clockPort->portName;
    std::string clockModelChannelName = clockLocalName + "_sink";
    BundleType clockChannelType = clockPort->type;
    std::string targetPrefix = "~" + circuit.getName().str() + "|";
    std::string rewriteError;
    auto retarget = [&](Annotation &annotation, llvm::StringRef member,
                        const std::string &from, const std::string &to) {
      auto entries = annotation.getMember<mlir::ArrayAttr>(member);
      if (!entries)
        return 0u;
      llvm::SmallVector<mlir::Attribute> updated;
      unsigned changed = 0;
      for (auto entry : entries) {
        if (auto value = mlir::dyn_cast<mlir::StringAttr>(entry);
            value && value.getValue() == from) {
          updated.push_back(mlir::StringAttr::get(&context, to));
          ++changed;
        } else {
          updated.push_back(entry);
        }
      }
      if (changed)
        annotation.setMember(member, mlir::ArrayAttr::get(&context, updated));
      return changed;
    };
    if (llvm::StringRef(argv[7]) == "all" && rewriteInputsWithOutput) {
      auto model = mlir::dyn_cast<FModuleOp>(oldModel.getOperation());
      if (mlir::failed(goldengate::consumeFAMEModelDontTouches(
              circuit, {model}, rewriteError)))
        return fail("FAME model DontTouch consumption: " + rewriteError);
      if (mlir::failed(goldengate::removeFAMEAncillaryTopClockConnects(
              hierarchy->top, firstInstance, rewriteError)))
        return fail("FAME ancillary top clock removal: " + rewriteError);
    }
    llvm::SmallVector<std::string> channelNames;
    for (const auto *selected : selectedPorts) {
      // Each port replacement clones the instance. Rebuild the hierarchy so
      // the next channel is resolved against live FIRRTL operations.
      std::string hierarchyError;
      auto currentHierarchy =
          goldengate::analyzeTopHierarchy(circuit, hierarchyError);
      if (!currentHierarchy)
        return fail("FAME input channel hierarchy: " + hierarchyError);
      auto binding = *selected->binding;
      binding.instance = {};
      for (auto candidate : currentHierarchy->top.getOps<InstanceOp>())
        if (candidate.getName() == modelInstanceName &&
            candidate.getModuleName() == oldModel.getModuleName()) {
          if (binding.instance)
            return fail("FAME model instance is not unique");
          binding.instance = candidate;
        }
      if (!binding.instance)
        return fail("FAME model instance disappeared during input rewrite");
      binding.instancePorts.clear();
      for (const auto &name : originalPortNames.at(binding.globalName)) {
        bool found = false;
        for (unsigned i = 0; i < oldModel.getNumPorts(); ++i)
          if (oldModel.getPortName(i) == name) {
            binding.instancePorts.push_back(i);
            found = true;
            break;
          }
        if (!found)
          return fail("FAME model input port disappeared: " + name);
      }
      auto port = *selected;
      port.binding = &binding;
      struct TargetRename {
        std::string oldTop, newTop, oldModel, newModel;
      };
      llvm::SmallVector<TargetRename> renames;
      auto removeCommonPrefix = [](llvm::StringRef name,
                                   llvm::StringRef channel) {
        while (!name.empty() && !channel.empty() &&
               name.front() == channel.front()) {
          name = name.drop_front();
          channel = channel.drop_front();
        }
        return name;
      };
      for (unsigned modelPort : binding.instancePorts) {
        if (binding.instance.getPortNameStr(modelPort) !=
            oldModel.getPortName(modelPort))
          return fail("FAME model input port identity changed");
        std::string oldModelName = oldModel.getPortName(modelPort).str();
        std::string oldTopName;
        for (const auto &connection : currentHierarchy->connections)
          if (connection.instance == binding.instance &&
              connection.instancePort == modelPort)
            oldTopName =
                currentHierarchy->top.getPortName(connection.topPort).str();
        if (oldTopName.empty())
          return fail("FAME input channel has no old top port");
        std::string topSuffix, modelSuffix;
        if (binding.instancePorts.size() > 1) {
          topSuffix =
              ("." + removeCommonPrefix(oldTopName, binding.globalName)).str();
          modelSuffix = ("." + removeCommonPrefix(
                                   oldModelName, binding.portGroup->name))
                            .str();
        }
        renames.push_back({
            targetPrefix + currentHierarchy->top.getName().str() + ">" + oldTopName,
            targetPrefix + currentHierarchy->top.getName().str() + ">" +
                port.portName + ".bits" + topSuffix,
            targetPrefix + oldModel.getModuleName().str() + ">" + oldModelName,
            targetPrefix + oldModel.getModuleName().str() + ">" +
                binding.portGroup->name + "_sink.bits" + modelSuffix});
      }
      if (mlir::failed(goldengate::rewriteFAMEInputChannel(
              *currentHierarchy, port, rewriteError)))
        return fail("FAME input channel rewrite: " + rewriteError);
      for (const auto &rename : renames) {
        if (mlir::failed(goldengate::transferFAMEWrapperDontTouch(
                circuit, rename.oldTop, rename.newTop, rewriteError)))
          return fail("FAME wrapper DontTouch transfer: " + rewriteError);
        if (mlir::failed(goldengate::transferFAMEPortDebugTargets(
                circuit, rename.oldTop, rename.newTop, rewriteError)) ||
            mlir::failed(goldengate::transferFAMEPortDebugTargets(
                circuit, rename.oldModel, rename.newModel, rewriteError)))
          return fail("FAME input debug target transfer: " + rewriteError);
      }
      // SFC's RenameMap moves each selected channel leaf to its payload
      // field. Retain unrelated bridge and channel annotations.
      llvm::SmallVector<mlir::Attribute> updatedAnnotations;
      unsigned topTargets = 0, modelTargets = 0, readySinkTargets = 0;
      unsigned validSinkTargets = 0;
      for (auto attr : circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations")) {
        Annotation annotation(attr);
        auto globalName = annotation.getMember<mlir::StringAttr>("globalName");
        auto localName = annotation.getMember<mlir::StringAttr>("localName");
        if (annotation.isClass(goldengate::AnnotationClasses::ChannelConnection)) {
          if (globalName && globalName.getValue() == binding.globalName)
            for (const auto &rename : renames)
              topTargets += retarget(annotation, "sinks", rename.oldTop,
                                     rename.newTop);
          // Handshake metadata can name a leaf of this channel in another
          // annotation, such as readySink or validSink.
          if (auto info = annotation.getMember<mlir::DictionaryAttr>("channelInfo")) {
            for (const auto &rename : renames) {
              mlir::NamedAttrList updatedInfo(info);
              if (auto readySink = info.getAs<mlir::StringAttr>("readySink");
                  readySink && readySink.getValue() == rename.oldTop) {
                updatedInfo.set(
                    "readySink", mlir::StringAttr::get(&context, rename.newTop));
                ++readySinkTargets;
              }
              if (auto validSink = info.getAs<mlir::StringAttr>("validSink");
                  validSink && validSink.getValue() == rename.oldTop) {
                updatedInfo.set(
                    "validSink", mlir::StringAttr::get(&context, rename.newTop));
                ++validSinkTargets;
              }
              info = updatedInfo.getDictionary(&context);
            }
            annotation.setMember("channelInfo", info);
          }
        }
        if (annotation.isClass(goldengate::AnnotationClasses::ChannelPorts) &&
            localName && localName.getValue() == binding.portGroup->name)
          for (const auto &rename : renames)
            modelTargets += retarget(annotation, "ports", rename.oldModel,
                                     rename.newModel);
        updatedAnnotations.push_back(annotation.getAttr());
      }
      auto channelInfo = llvm::find_if(analyzedChannels, [&](const auto &entry) {
        return entry.name == binding.globalName;
      });
      if (channelInfo == analyzedChannels.end() ||
          topTargets != renames.size() || modelTargets != renames.size() ||
          readySinkTargets !=
              (channelInfo->kind == goldengate::ChannelKind::DecoupledReverse) ||
          validSinkTargets !=
              (channelInfo->kind == goldengate::ChannelKind::DecoupledForward))
        return fail("FAME input channel annotation targets were not unique");
      circuit->setAttr("rawAnnotations",
                       mlir::ArrayAttr::get(&context, updatedAnnotations));
      channelNames.push_back(binding.portGroup->name);
    }
    llvm::SmallVector<std::string> outputNames;
    llvm::SmallVector<goldengate::LocalChannelDependency> outputDependencies;
    for (const auto &selectedOutput : selectedOutputs) {
      std::string hierarchyError;
      auto currentHierarchy =
          goldengate::analyzeTopHierarchy(circuit, hierarchyError);
      if (!currentHierarchy)
        return fail("FAME output channel hierarchy: " + hierarchyError);
      auto binding = *selectedOutput.port->binding;
      binding.instance = {};
      for (auto candidate : currentHierarchy->top.getOps<InstanceOp>())
        if (candidate.getName() == modelInstanceName &&
            candidate.getModuleName() == oldModel.getModuleName()) {
          if (binding.instance)
            return fail("FAME output model instance is not unique");
          binding.instance = candidate;
        }
      if (!binding.instance)
        return fail("FAME output model instance disappeared");
      binding.instancePorts.clear();
      for (const auto &name : selectedOutput.modelPortNames) {
        bool found = false;
        for (unsigned i = 0; i < oldModel.getNumPorts(); ++i)
          if (oldModel.getPortName(i) == name) {
            binding.instancePorts.push_back(i);
            found = true;
            break;
          }
        if (!found)
          return fail("FAME output model port disappeared: " + name);
      }
      auto port = *selectedOutput.port;
      port.binding = &binding;
      struct TargetRename {
        std::string oldTop, newTop, oldModel, newModel;
      };
      llvm::SmallVector<TargetRename> renames;
      auto removeCommonPrefix = [](llvm::StringRef name,
                                   llvm::StringRef channel) {
        while (!name.empty() && !channel.empty() &&
               name.front() == channel.front()) {
          name = name.drop_front();
          channel = channel.drop_front();
        }
        return name;
      };
      for (unsigned modelPort : binding.instancePorts) {
        std::optional<unsigned> topPort;
        for (const auto &connection : currentHierarchy->connections)
          if (connection.instance == binding.instance &&
              connection.instancePort == modelPort) {
            if (topPort)
              return fail("FAME output channel has multiple top connections");
            topPort = connection.topPort;
          }
        if (!topPort)
          return fail("FAME output channel lost a top port");
        auto oldTopName = currentHierarchy->top.getPortName(*topPort);
        auto oldModelName = oldModel.getPortName(modelPort);
        std::string topSuffix, modelSuffix;
        if (binding.instancePorts.size() > 1) {
          topSuffix = ("." + removeCommonPrefix(oldTopName,
                                                  binding.globalName)).str();
          modelSuffix = ("." + removeCommonPrefix(
                                   oldModelName, binding.portGroup->name)).str();
        }
        renames.push_back({
            targetPrefix + currentHierarchy->top.getName().str() + ">" +
                oldTopName.str(),
            targetPrefix + currentHierarchy->top.getName().str() + ">" +
                port.portName + ".bits" + topSuffix,
            targetPrefix + oldModel.getModuleName().str() + ">" +
                oldModelName.str(),
            targetPrefix + oldModel.getModuleName().str() + ">" +
                binding.portGroup->name + "_source.bits" + modelSuffix});
      }
      if (mlir::failed(goldengate::rewriteFAMEOutputChannel(
              *currentHierarchy, port, rewriteError)))
        return fail("FAME output channel rewrite: " + rewriteError);
      for (const auto &rename : renames) {
        if (mlir::failed(goldengate::transferFAMEWrapperDontTouch(
                circuit, rename.oldTop, rename.newTop, rewriteError)))
          return fail("FAME wrapper DontTouch transfer: " + rewriteError);
        if (mlir::failed(goldengate::transferFAMEPortDebugTargets(
                circuit, rename.oldTop, rename.newTop, rewriteError)) ||
            mlir::failed(goldengate::transferFAMEPortDebugTargets(
                circuit, rename.oldModel, rename.newModel, rewriteError)))
          return fail("FAME output debug target transfer: " + rewriteError);
      }
      llvm::SmallVector<mlir::Attribute> updatedAnnotations;
      unsigned topTargets = 0, modelTargets = 0;
      for (auto attr : circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations")) {
        Annotation annotation(attr);
        auto globalName = annotation.getMember<mlir::StringAttr>("globalName");
        auto localName = annotation.getMember<mlir::StringAttr>("localName");
        if (annotation.isClass(goldengate::AnnotationClasses::ChannelConnection)) {
          if (globalName && globalName.getValue() == binding.globalName)
            for (const auto &rename : renames)
              topTargets += retarget(annotation, "sources", rename.oldTop,
                                     rename.newTop);
          if (auto info = annotation.getMember<mlir::DictionaryAttr>("channelInfo")) {
            mlir::NamedAttrList updated(info);
            for (const auto &rename : renames)
              for (llvm::StringRef field : {"readySource", "validSource"})
                if (auto value = info.getAs<mlir::StringAttr>(field);
                    value && value.getValue() == rename.oldTop)
                  updated.set(field, mlir::StringAttr::get(
                                         &context, rename.newTop));
            annotation.setMember("channelInfo", updated.getDictionary(&context));
          }
        }
        if (annotation.isClass(goldengate::AnnotationClasses::ChannelPorts) &&
            localName && localName.getValue() == binding.portGroup->name)
          for (const auto &rename : renames)
            modelTargets += retarget(annotation, "ports", rename.oldModel,
                                     rename.newModel);
        updatedAnnotations.push_back(annotation.getAttr());
      }
      if (topTargets != renames.size() || modelTargets != renames.size())
        return fail("FAME output annotation targets were not unique");
      circuit->setAttr("rawAnnotations",
                       mlir::ArrayAttr::get(&context, updatedAnnotations));
      outputNames.push_back(binding.portGroup->name);
      outputDependencies.push_back(selectedOutput.dependency);
    }
    auto model = mlir::dyn_cast<FModuleOp>(oldModel.getOperation());
    if (mlir::failed(goldengate::addFAMEHostControl(circuit, model,
                                                   rewriteError)))
      return fail("FAME host-control construction: " + rewriteError);
    llvm::SmallVector<goldengate::FAMEFiredChannel> firedChannels;
    for (const auto &name : channelNames)
      firedChannels.push_back({name, true, {}});
    for (const auto &name : outputNames)
      firedChannels.push_back({name, false, {}});
    if (mlir::failed(goldengate::ensureFAMEFiredRegisters(
            model, firedChannels, rewriteError)))
      return fail("FAME fired-register construction: " + rewriteError);
    if (mlir::failed(goldengate::rewriteFAMEInputReadies(
            model, channelNames, rewriteError)))
      return fail("FAME input-ready construction: " + rewriteError);
    if (!outputDependencies.empty() &&
        mlir::failed(goldengate::rewriteFAMEOutputValids(
            model, outputDependencies, rewriteError)))
      return fail("FAME output-valid construction: " + rewriteError);
    if (mlir::failed(goldengate::addFAMEClockChannelToken(
            hierarchy->top, model, clockInstanceName, clockTopPortName,
            clockModelPortName, clockTopChannelName, clockModelChannelName,
            clockChannelType, rewriteError)))
      return fail("FAME target clock token construction: " + rewriteError);
    std::string oldClockTopTarget = targetPrefix + hierarchy->top.getName().str() +
                                    ">" + clockTopPortName;
    std::string newClockTopTarget = targetPrefix + hierarchy->top.getName().str() +
                                    ">" + clockTopChannelName + ".bits";
    std::string oldClockModelTarget = targetPrefix + model.getName().str() +
                                      ">" + clockModelPortName;
    std::string newClockModelTarget = targetPrefix + model.getName().str() +
                                      ">" + clockModelChannelName + ".bits";
    llvm::SmallVector<mlir::Attribute> clockAnnotations;
    unsigned clockTopTargets = 0, clockModelTargets = 0;
    for (auto attr : circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations")) {
      Annotation annotation(attr);
      auto globalName = annotation.getMember<mlir::StringAttr>("globalName");
      auto localName = annotation.getMember<mlir::StringAttr>("localName");
      if (annotation.isClass(goldengate::AnnotationClasses::ChannelConnection) &&
          globalName && globalName.getValue() == clockGlobalName)
        clockTopTargets += retarget(annotation, "sinks", oldClockTopTarget,
                                    newClockTopTarget);
      if (annotation.isClass(goldengate::AnnotationClasses::ChannelPorts) &&
          localName && localName.getValue() == clockLocalName)
        clockModelTargets += retarget(annotation, "ports", oldClockModelTarget,
                                      newClockModelTarget);
      clockAnnotations.push_back(annotation.getAttr());
    }
    if (clockTopTargets != 1 || clockModelTargets != 1)
      return fail("FAME target clock token annotation targets were not unique");
    circuit->setAttr("rawAnnotations",
                     mlir::ArrayAttr::get(&context, clockAnnotations));
    mlir::Value clockToken = model.getBodyBlock()->getArgument(model.getNumPorts() - 1);
    mlir::OpBuilder tokenBuilder(&model.getBodyBlock()->front());
    mlir::Value clockBits = tokenBuilder.create<SubfieldOp>(model.getLoc(),
                                                             clockToken, "bits");
    mlir::Value clockEnable =
        tokenBuilder.create<AsUIntPrimOp>(model.getLoc(), clockBits).getResult();
    for (auto &channel : firedChannels)
      channel.clockDomainEnable = clockEnable;
    if (mlir::failed(goldengate::addFAMEClockEnable(
            model, clockModelPortName, clockEnable, rewriteError)))
      return fail("FAME target clock enable construction: " + rewriteError);
    if (!outputNames.empty()) {
      // The Scala FAME clock metadata uses the buffered clock enable for
      // outputs, while input channels use the incoming clock token.
      auto outputClockEnableValue = goldengate::lookupFAMEClockEnable(
          model, clockModelPortName, rewriteError);
      if (!outputClockEnableValue)
        return fail("FAME output clock enable: " + rewriteError);
      auto outputClockEnableReg =
          outputClockEnableValue.getDefiningOp<RegResetOp>();
      // FAME1's output-channel clock flag is asUInt(buffered enable).  Keep
      // that operation explicit even when this single-clock enable is already
      // UInt<1>, so the generated fired-state rules retain SFC's clock cast.
      mlir::OpBuilder enableBuilder(outputClockEnableReg);
      enableBuilder.setInsertionPointAfter(outputClockEnableReg);
      mlir::Value outputClockEnable =
          enableBuilder
              .create<AsUIntPrimOp>(model.getLoc(),
                                    outputClockEnableReg.getResult())
              .getResult();
      for (auto &channel : firedChannels)
        if (!channel.isInput)
          channel.clockDomainEnable = outputClockEnable;
    }
    if (mlir::failed(goldengate::rewriteFAMEFiredStates(
            model, firedChannels, rewriteError)))
      return fail("FAME fired-state construction: " + rewriteError);
    if (mlir::failed(goldengate::addFAMEClockGate(
            circuit, model, clockModelPortName, rewriteError)))
      return fail("FAME target clock gate construction: " + rewriteError);
    if (mlir::failed(goldengate::removeFAMETargetClockPort(
            hierarchy->top, model, clockInstanceName, clockTopPortName,
            clockModelPortName, rewriteError)))
      return fail("FAME target clock port removal: " + rewriteError);
    if (mlir::failed(goldengate::internalizeFAMEOutputClocks(
            hierarchy->top, model, clockInstanceName, rewriteError)))
      return fail("FAME output clock internalization: " + rewriteError);
    llvm::SmallVector<llvm::StringRef> unusedOutputs;
    for (const auto &name : unusedOutputNames)
      unusedOutputs.push_back(name);
    if (mlir::failed(goldengate::internalizeFAMEUnusedOutputs(
            circuit, model, unusedOutputs, rewriteError)))
      return fail("FAME unused output internalization: " + rewriteError);
    // This is a partial boundary until every model output is channelized.
    if (mlir::failed(goldengate::rewriteFAMEFinishing(
            model, channelNames, outputNames, clockLocalName, rewriteError)))
      return fail("FAME partial finishing construction: " + rewriteError);
    if (mlir::failed(goldengate::groupFAMEChannelPorts(
            hierarchy->top, model, clockInstanceName,
            clockModelPortName + "_sink", rewriteError)))
      return fail("FAME channel port grouping: " + rewriteError);
    if (llvm::StringRef(argv[7]) == "all" && rewriteInputsWithOutput) {
      if (mlir::failed(goldengate::removeFAMEStaleTopClocks(
              hierarchy->top, rewriteError)))
        return fail("FAME stale top clock removal: " + rewriteError);
      llvm::SmallVector<llvm::StringRef> retainedTopPorts;
      for (const auto &name : retainedTopPortNames)
        retainedTopPorts.push_back(name);
      llvm::SmallVector<llvm::StringRef> orderedTopPorts;
      for (const auto &port : famePlan->sinks)
        orderedTopPorts.push_back(port.portName);
      for (const auto &port : famePlan->sources)
        orderedTopPorts.push_back(port.portName);
      if (mlir::failed(goldengate::orderFAMETopPorts(
              hierarchy->top, retainedTopPorts, orderedTopPorts, rewriteError)))
        return fail("FAME top port ordering: " + rewriteError);
    }
    if (mlir::failed(mlir::verify(*module)))
      return fail("FAME input channel rewrite produced invalid FIRRTL IR");
    // Keep an executable FIRRTL boundary alongside the MLIR checkpoint.  It
    // lets the transformed CIRCT operations be compared directly with SFC's
    // post-fame-transform.fir, before any downstream RTL lowering.
    llvm::SmallString<256> firPath(outputDir);
    llvm::sys::path::append(firPath, "post-fame-transform.fir");
    std::error_code firError;
    llvm::raw_fd_ostream firOut(firPath, firError);
    if (firError)
      return fail("cannot write FAME FIRRTL: " + firError.message());
    if (mlir::failed(exportFIRFile(*module, firOut, std::nullopt,
                                  exportFIRVersion)))
      return fail("cannot export FAME FIRRTL");
    llvm::SmallString<256> annotationPath(outputDir);
    llvm::sys::path::append(annotationPath, "post-fame-transform.json");
    if (mlir::failed(goldengate::emitFAMEAnnotations(circuit, annotationPath,
                                                     rewriteError)))
      return fail("FAME annotation emission: " + rewriteError);
    llvm::sys::path::remove_filename(annotationPath);
    llvm::sys::path::append(annotationPath, "post-fame-transform-all.json");
    if (mlir::failed(goldengate::emitAllAnnotations(circuit, annotationPath,
                                                    rewriteError)))
      return fail("FAME retained annotation emission: " + rewriteError);
    llvm::SmallString<256> rewrittenPath(outputDir);
    llvm::sys::path::append(rewrittenPath, !outputNames.empty()
                                              ? "input-output-channel.mlir"
                                              : "input-channel.mlir");
    std::error_code writeError;
    llvm::raw_fd_ostream rewrittenOut(rewrittenPath, writeError);
    if (writeError)
      return fail("cannot write input-channel MLIR: " + writeError.message());
    module->print(rewrittenOut);
    rewrittenOut << '\n';
    llvm::outs() << "Rewrote FAME channel ports and controls in "
                 << rewrittenPath << '\n';
    return 0;
  }
  llvm::json::Array fameSinks, fameSources, staleTopPorts, retainedTopPorts;
  auto typeName = [](BundleType type) {
    std::string spelling;
    llvm::raw_string_ostream out(spelling);
    type.print(out);
    return spelling;
  };
  for (const auto &port : famePlan->sinks)
    fameSinks.push_back(llvm::json::Object{
        {"global_name", port.binding->globalName}, {"port", port.portName},
        {"type", typeName(port.type)}});
  for (const auto &port : famePlan->sources)
    fameSources.push_back(llvm::json::Object{
        {"global_name", port.binding->globalName}, {"port", port.portName},
        {"type", typeName(port.type)}});
  for (unsigned port : famePlan->staleTopPorts)
    staleTopPorts.push_back(hierarchy->top.getPortName(port).str());
  for (unsigned i = 0, n = hierarchy->top.getPorts().size(); i != n; ++i)
    if (!llvm::is_contained(famePlan->staleTopPorts, i))
      retainedTopPorts.push_back(hierarchy->top.getPortName(i).str());
  llvm::json::Object fameTopPortPlan{
      {"sinks", std::move(fameSinks)},
      {"sources", std::move(fameSources)},
      {"stale_top_ports", std::move(staleTopPorts)},
      {"retained_top_ports", std::move(retainedTopPorts)}};

  llvm::json::Array localChannelDependencies;
  for (auto model : transformedModelOps) {
    auto internal = mlir::dyn_cast<FModuleOp>(model.getOperation());
    if (!internal)
      return fail("FAME transform targets an external module");
    for (auto &dependency :
         goldengate::analyzeLocalChannelDependencies(internal, typedBindings)) {
      llvm::json::Array inputs, unresolved, causes;
      for (const auto &name : dependency.inputChannels)
        inputs.push_back(name);
      for (const auto &name : dependency.unresolvedPorts)
        unresolved.push_back(name);
      for (const auto &cause : dependency.unresolvedCauses)
        causes.push_back(cause);
      localChannelDependencies.push_back(llvm::json::Object{
          {"module", internal.getName().str()},
          {"output_channel", dependency.outputChannel},
          {"input_channels", std::move(inputs)},
          {"unresolved_ports", std::move(unresolved)},
          {"unresolved_causes", std::move(causes)}});
    }
  }

  llvm::json::Array modules;
  unsigned moduleCount = 0, extmoduleCount = 0, portCount = 0;
  unsigned instanceCount = 0;
  for (auto &op : circuit.getBodyBlock()->getOperations()) {
    auto mod = mlir::dyn_cast<FModuleLike>(&op);
    if (!mod)
      continue;
    bool external = mlir::isa<FExtModuleOp>(&op);
    external ? ++extmoduleCount : ++moduleCount;
    llvm::json::Array ports;
    for (auto port : mod.getPorts()) {
      ports.push_back(port.name.getValue().str());
      ++portCount;
    }
    llvm::json::Array instances;
    op.walk([&](InstanceOp instance) {
      instances.push_back(llvm::json::Object{
          {"name", instance.getName().str()},
          {"module", instance.getModuleName().str()}});
      ++instanceCount;
    });
    modules.push_back(llvm::json::Object{
        {"name", mod.getModuleName().str()}, {"external", external},
        {"ports", std::move(ports)}, {"instances", std::move(instances)}});
  }

  llvm::json::Object annotationClasses;
  for (const auto &[name, count] : classes)
    annotationClasses[name] = count;
  llvm::json::Object report{
      {"circuit", circuit.getName().str()},
      {"module_count", moduleCount},
      {"extmodule_count", extmoduleCount},
      {"port_count", portCount},
      {"instance_count", instanceCount},
      {"annotation_count", rawAnnotations.size()},
      {"deduplicated_embedded_annotations", deduplicatedEmbeddedAnnotations},
      {"annotation_classes", std::move(annotationClasses)},
      {"bridge_instances", std::move(bridgeInstances)},
      {"channel_ports", std::move(channelPorts)},
      {"channel_connections", std::move(channelConnections)},
      {"top_connections", std::move(topConnections)},
      {"model_channel_bindings", std::move(modelChannelBindings)},
      {"fame_top_port_plan", std::move(fameTopPortPlan)},
      {"local_channel_dependencies", std::move(localChannelDependencies)},
      {"transformed_modules", std::move(transformedModules)},
      {"modules", std::move(modules)}};

  llvm::SmallString<256> irPath(outputDir);
  llvm::sys::path::append(irPath, "input.mlir");
  std::error_code error;
  llvm::raw_fd_ostream irOut(irPath, error);
  if (error)
    return fail("cannot write MLIR output: " + error.message());
  module->print(irOut);
  irOut << '\n';
  irOut.close();

  llvm::SmallString<256> reportPath(outputDir);
  llvm::sys::path::append(reportPath, "analysis.json");
  llvm::raw_fd_ostream reportOut(reportPath, error);
  if (error)
    return fail("cannot write analysis output: " + error.message());
  reportOut << llvm::formatv("{0:2}\n", llvm::json::Value(std::move(report)));
  reportOut.close();
  llvm::outs() << "Imported " << firPath << " into " << irPath << '\n';
  return 0;
}
