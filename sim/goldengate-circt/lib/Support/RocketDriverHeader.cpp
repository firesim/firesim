// See LICENSE for license details.
// Oracle: FPGATop.genHeader and Widget.genWidgetHeaders/genConstructor.
// Input: assembled Rocket F1Shim, retained annotations, allocated live banks,
// and an interface .const.h.
// Consumes no annotations; extends the sole .const.h OutputFile.
// Mutates only rawAnnotations, after all emitters succeed on a private clone.
// InstanceGraph/SSA checks belong to the individual native header emitters.
// Hardware, targets, clocks, channels and hierarchy analyses are preserved.
#include "goldengate/RocketDriverHeader.h"
#include "goldengate/SimulationMasterHeader.h"
#include "goldengate/ClockBridgeHeader.h"
#include "goldengate/ResetPulseHeader.h"
#include "goldengate/LoadMemHeader.h"
#include "goldengate/HostMemoryGeometry.h"
#include "goldengate/PeekPokeHeader.h"
#include "goldengate/UARTHeader.h"
#include "goldengate/TSIHeader.h"
#include "goldengate/DMIHeader.h"
#include "goldengate/DMIBridge.h"
#include "goldengate/BlockDevHeader.h"
#include "goldengate/NICHeader.h"
#include "goldengate/TracerVHeader.h"
#include "goldengate/CospikeDriverHeader.h"
#include "goldengate/CPUManagedStreamHeader.h"
#include "goldengate/FASEDHeader.h"
#include "goldengate/PrintBridgeHeader.h"
#include "goldengate/AutoCounterBridge.h"
#include "goldengate/AssertionBridge.h"
#include "goldengate/AnnotationClasses.h"
#include "FIRRTLDriverRoutes.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/OwningOpRef.h"

using namespace mlir;
using namespace circt::firrtl;

static LogicalResult prepareCTCDriverHeader(CircuitOp circuit, std::string &error) {
  auto reject = [&](StringRef reason) { error = reason.str(); return failure(); };
  goldengate::detail::DriverRoutes routes(circuit);
  auto live = [&](StringRef name) -> FModuleOp {
    auto module = routes.find(name);
    SmallVector<InstanceOp> path;
    return routes.path(module, path) ? module : FModuleOp{};
  };
  auto streamIndex = [&](bool incoming) -> std::optional<unsigned> {
    auto transport = live(incoming ? "GGCPUStreamWrite" : "GGCPUStreamRead");
    if (!transport) return std::nullopt;
    auto streams = transport->getAttrOfType<ArrayAttr>(
        incoming ? "goldengate.sinkStreams" : "goldengate.sourceStreams");
    if (!streams) return std::nullopt;
    std::optional<unsigned> found;
    for (auto [index, attr] : llvm::enumerate(streams)) {
      auto row = dyn_cast<DictionaryAttr>(attr);
      if (!row || row.getAs<StringAttr>("name") != (incoming ?
            "CTCBRIDGEMODULE_0_from_cpu_stream" : "CTCBRIDGEMODULE_0_to_cpu_stream")) continue;
      auto position = row.getAs<IntegerAttr>("index"), depth = row.getAs<IntegerAttr>("depth");
      if (found || !position || position.getInt() != int64_t(index) ||
          !depth || depth.getInt() != 3072)
        return std::nullopt;
      found = index;
    }
    return found;
  };
  auto source = streamIndex(false), sink = streamIndex(true);
  auto decoder = live("GGControlAddressDecode");
  auto bank = live("GGCTCMMIOBank"), adapter = live("GGCTCMCRFile");
  if (!source || !sink || !decoder || !bank || !adapter)
    return reject("CTC driver needs live duplex streams and control modules");
  auto binding = [&](StringRef wrapper, StringRef attrName) -> DictionaryAttr {
    auto module = live(wrapper);
    auto entries = module ? module->getAttrOfType<ArrayAttr>(attrName) : ArrayAttr{};
    DictionaryAttr found;
    if (entries)
      for (auto attr : entries) {
        auto row = dyn_cast<DictionaryAttr>(attr);
        if (!row || row.getAs<StringAttr>("port") != "ctc_ctrl") continue;
        if (found || row.getAs<StringAttr>("name") != "CTCBridgeModule_0") return {};
        found = row;
      }
    return found;
  };
  auto write = binding("GGControlWidgetWriteWrapper", "goldengate.controlWriteBindings");
  auto read = binding("GGControlReadDispatchWrapper", "goldengate.controlReadBindings");
  auto slave = write ? write.getAs<IntegerAttr>("slave") : IntegerAttr{};
  auto regions = decoder->getAttrOfType<ArrayAttr>("goldengate.controlRegions");
  if (!write || write != read || !slave || slave.getInt() < 0 ||
      !regions || uint64_t(slave.getInt()) >= regions.size())
    return reject("CTC driver read/write control bindings differ");
  auto region = dyn_cast<DictionaryAttr>(regions[slave.getInt()]);
  auto start = region ? region.getAs<IntegerAttr>("start") : IntegerAttr{};
  if (!start || start.getInt() < 0 || start.getInt() % 4 ||
      region.getAs<StringAttr>("name") != "CTCBridgeModule_0")
    return reject("CTC driver done register has no allocated address");
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  SmallVector<Attribute> updated(raw.begin(), raw.end());
  OpBuilder b(circuit.getContext());
  bool found = false;
  for (auto &attr : updated) {
    auto row = dyn_cast<DictionaryAttr>(attr);
    if (!row || row.getAs<StringAttr>("class") != goldengate::AnnotationClasses::OutputFile ||
        row.getAs<StringAttr>("fileSuffix") != ".const.h") continue;
    auto body = row.getAs<StringAttr>("body");
    if (found || !body) return reject("CTC driver requires a unique interface header");
    found = true;
    auto snippet = "\n#ifdef GET_INCLUDES\n#include \"bridges/ctc.h\"\n#endif\n"
        "#ifdef GET_SUBSTRUCT_CHECKS\n"
        "static_assert(offsetof(CTCBRIDGEMODULE_struct, done) == 0);\n"
        "static_assert(sizeof(CTCBRIDGEMODULE_struct) == sizeof(uint64_t));\n#endif\n"
        "#ifdef GET_BRIDGE_CONSTRUCTOR\n"
        "registry.add_widget(new ctc_t(simif, *registry.get_stream_engine(), CTCBRIDGEMODULE_struct{.done = " +
        std::to_string(start.getInt()) + "}, 0, args, " + std::to_string(*source) +
        ", 3072, " + std::to_string(*sink) + ", 3072));\n#endif\n";
    NamedAttrList output(row);
    output.set("body", b.getStringAttr(body.getValue().str() + snippet));
    attr = output.getDictionary(circuit.getContext());
  }
  if (!found) return reject("CTC driver interface header is absent");
  circuit->setAttr("rawAnnotations", b.getArrayAttr(updated));
  return success();
}

LogicalResult goldengate::prepareRocketDriverHeaders(CircuitOp circuit,
    std::string &error) {
  auto reject = [&](StringRef reason) { error = reason.str(); return failure(); };
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (circuit.getName() != "F1Shim" || !raw)
    return reject("Rocket driver headers require the assembled F1Shim and retained annotations");
  bool hasMemory;
  if(failed(getHostMemoryEnabled(circuit,hasMemory,error)))return failure();
  bool hasTracerV = false, hasBlockDev = false, hasUART = false, hasTSI = false, hasCPU = false, isF2 = false, hasCospike = false;
  unsigned dmiCount;if(failed(getDMIBridgeCount(circuit,dmiCount,error)))return failure();
  for (auto attr : raw) {
    auto row = dyn_cast<DictionaryAttr>(attr);
    hasTracerV |= row && row.getAs<StringAttr>("class") == AnnotationClasses::BridgeIO &&
        row.getAs<StringAttr>("widgetClass") == "firechip.goldengateimplementations.TracerVBridgeModule";
    hasCospike |= row && row.getAs<StringAttr>("class") == AnnotationClasses::BridgeIO &&
        row.getAs<StringAttr>("widgetClass") == "firechip.goldengateimplementations.CospikeBridgeModule";
    hasBlockDev |= row && row.getAs<StringAttr>("class") == AnnotationClasses::BridgeIO &&
        row.getAs<StringAttr>("widgetClass") == "firechip.goldengateimplementations.BlockDevBridgeModule";
    hasUART |= row && row.getAs<StringAttr>("class") == AnnotationClasses::BridgeIO &&
        row.getAs<StringAttr>("widgetClass") == "firechip.goldengateimplementations.UARTBridgeModule";
    hasTSI |= row && row.getAs<StringAttr>("class") == AnnotationClasses::BridgeIO &&
        row.getAs<StringAttr>("widgetClass") == "firechip.goldengateimplementations.TSIBridgeModule";
  }
  for (auto m : circuit.getOps<FModuleOp>()) {
    hasCPU |= m.getName() == "GGCPUStreamRead";
    if (m.getName() == "F1Shim")
      for (auto port : m.getPorts()) isF2 |= port.name == "io_pcim";
  }
  OwningOpRef<CircuitOp> staged(cast<CircuitOp>(circuit->clone()));
  // Retain the established production constructor order. Each emitter checks
  // the live allocated registry, rather than assuming an SFC absolute address.
  using Emitter = LogicalResult (*)(CircuitOp, std::string &);
  for (auto [name, emit] : {
      std::pair<StringRef, Emitter>{"SimulationMaster", prepareSimulationMasterHeader},
      {"ClockBridge", prepareClockBridgeHeader}, {"ResetPulse", prepareResetPulseHeader},
      {"LoadMem", prepareLoadMemHeader}, {"PeekPoke", preparePeekPokeHeader},
      {"UART", prepareUARTHeader}, {"TSI", prepareTSIHeader}, {"DMI", prepareDMIHeader},
      {"BlockDev", prepareBlockDevHeader}, {"TracerV", prepareTracerVHeader},
      {"Cospike", prepareCospikeDriverHeader}}) {
    if (name == "LoadMem" && !hasMemory) continue;
    if (name == "TracerV" && !hasTracerV) continue;
    if (name == "Cospike" && !hasCospike) continue;
    if (name == "BlockDev" && !hasBlockDev) continue;
    if (name == "UART" && !hasUART) continue;
    if (name == "TSI" && !hasTSI) continue;
    if (name == "DMI" && !dmiCount) continue;
    if (failed(emit(*staged, error))) {
      error = name.str() + " driver header: " + error; return failure();
    }
  }
  FModuleOp printWrapper;
  for (auto m : staged->getOps<FModuleOp>()) if (m.getName() == "GGPrintBridgeHostWrapper") printWrapper = m;
  bool hasPrint = bool(printWrapper), hasNIC = false, hasNICBank = false;
  for (auto m : staged->getOps<FModuleOp>()) if (m.getName() == "GGNICMMIOBank") hasNICBank = true;
  for (auto row : raw) {
    auto d = dyn_cast<DictionaryAttr>(row);
    if (d && d.getAs<StringAttr>("class") == AnnotationClasses::BridgeIO &&
        d.getAs<StringAttr>("widgetClass") == AnnotationClasses::PrintBridgeModule) hasPrint = true;
    if (d && d.getAs<StringAttr>("class") == AnnotationClasses::BridgeIO &&
        d.getAs<StringAttr>("widgetClass") ==
            "firechip.goldengateimplementations.SimpleNICBridgeModule") hasNIC = true;
  }
  if (hasNIC != hasNICBank)
    return reject("SimpleNIC driver header needs matching native hardware and retained bridge identity");
  if (!hasCPU && !hasPrint) {
    // SFC instantiates no CPUManagedStreamWidget without any streams.
    OpBuilder b(circuit.getContext());
    auto annotations = staged->getOperation()->getAttrOfType<ArrayAttr>("rawAnnotations");
    SmallVector<Attribute> updated(annotations.begin(), annotations.end());
    auto output = [&](StringRef suffix, StringRef body) {
      updated.push_back(b.getDictionaryAttr({
          b.getNamedAttr("class", b.getStringAttr(AnnotationClasses::OutputFile)),
          b.getNamedAttr("fileSuffix", b.getStringAttr(suffix)),
          b.getNamedAttr("body", b.getStringAttr(body))}));
    };
    output(".peer2peer.const.yaml", "");
    if (isF2) output(".f2-cpu-stream-protocol.json",
        R"({"version":2,"platform":"f2","protocol":"disabled-no-streams","sources":[]})");
    staged->getOperation()->setAttr("rawAnnotations", b.getArrayAttr(updated));
  } else if (!hasPrint) {
    if (failed(prepareCPUManagedStreamHeader(*staged, error))) return failure();
  } else {
    auto bindings = printWrapper ? printWrapper->getAttrOfType<ArrayAttr>("goldengate.printHostBindings") : ArrayAttr();
    if (!bindings || bindings.empty()) return reject("Rocket Print driver needs the complete bound host catalog");
    SmallVector<FModuleOp> hosts;
    for (auto row : bindings) {
      auto d = dyn_cast<DictionaryAttr>(row); auto name = d ? d.getAs<StringAttr>("hostModule") : StringAttr();
      FModuleOp host;
      if (name) for (auto m : staged->getOps<FModuleOp>()) if (m.getName() == name) {
        if (host) return reject("Rocket Print driver has ambiguous host definitions"); host = m;
      }
      if (!host) return reject("Rocket Print driver host is missing from the live catalog");
      hosts.push_back(host);
    }
    std::string fragment, decoder, peerMap;
    DictionaryAttr f2StreamProtocol;
    if (failed(preparePrintBridgeAllocatedHeader(*staged, hosts, fragment, error, &peerMap, &f2StreamProtocol)) ||
        failed(preparePrintBridgeDecoderHeader(*staged, hosts, decoder, error))) return failure();
    // Embed the decoder under GET_INCLUDES so the ordinary OutputFile emitter
    // needs no special filename or driver build dependency. This header is
    // included again under each constructor phase, so omit its pragma once.
    StringRef include = "#include \"print-bridge-decoders.h\"";
    auto position = fragment.find(include.str());
    auto pragma = decoder.find("#pragma once\n");
    if (position == std::string::npos || pragma == std::string::npos)
      return reject("Rocket Print decoder/constructor header contract differs");
    decoder.erase(pragma, StringRef("#pragma once\n").size());
    fragment.replace(position, include.size(),
        "#ifndef GOLDENGATE_PRINT_BRIDGE_DECODERS\n#define GOLDENGATE_PRINT_BRIDGE_DECODERS\n" +
        decoder + "#endif // GOLDENGATE_PRINT_BRIDGE_DECODERS");
    OpBuilder b(circuit.getContext());
    auto annotations = staged->getOperation()->getAttrOfType<ArrayAttr>("rawAnnotations");
    SmallVector<Attribute> updated(annotations.begin(), annotations.end()); bool found = false;
    for (auto &row : updated) {
      auto d = dyn_cast<DictionaryAttr>(row); auto suffix = d ? d.getAs<StringAttr>("fileSuffix") : StringAttr();
      if (!d || d.getAs<StringAttr>("class") != AnnotationClasses::OutputFile || !suffix || suffix != ".const.h") continue;
      auto body = d.getAs<StringAttr>("body");
      if (found || !body || d.get("goldengate.cpuManagedStreamHeader") || d.get("goldengate.printBridgeHeader"))
        return reject("Rocket Print driver requires one unextended CPU/Print header");
      found = true; NamedAttrList output(d); output.set("body", b.getStringAttr(body.getValue().str() + fragment));
      output.set("goldengate.cpuManagedStreamHeader", b.getBoolAttr(true));
      output.set("goldengate.printBridgeHeader", b.getBoolAttr(true)); row = output.getDictionary(circuit.getContext());
    }
    if (!found) return reject("Rocket Print driver interface header is missing");
    updated.push_back(b.getDictionaryAttr({
        b.getNamedAttr("class", b.getStringAttr(AnnotationClasses::OutputFile)),
        b.getNamedAttr("fileSuffix", b.getStringAttr(".peer2peer.const.yaml")),
        b.getNamedAttr("body", b.getStringAttr(peerMap))}));
    if (f2StreamProtocol) {
      for (auto attr : updated) {
        auto d = dyn_cast<DictionaryAttr>(attr);
        if (d && d.getAs<StringAttr>("class") == AnnotationClasses::OutputFile &&
            d.getAs<StringAttr>("fileSuffix") == ".f2-cpu-stream-protocol.json")
          return reject("Rocket Print driver has duplicate F2 ACK protocol output");
      }
      updated.push_back(f2StreamProtocol);
    }
    staged->getOperation()->setAttr("rawAnnotations", b.getArrayAttr(updated));
  }
  // CSV widgets share this same allocation and constructor header. Discover
  // their original binding registry after platform wrapping; never allocate
  // a second CSV-only address space or infer addresses from widget indices.
  SmallVector<FModuleOp> csvHosts;
  if (failed(discoverBoundAutoCounterBridgeHosts(*staged, csvHosts, error))) return failure();
  if (!csvHosts.empty()) {
    SmallVector<FModuleOp> printHosts;
    if (printWrapper) {
      auto rows = printWrapper->getAttrOfType<ArrayAttr>("goldengate.printHostBindings");
      for (auto attr : rows) {
        auto row = cast<DictionaryAttr>(attr);
        auto name = row.getAs<StringAttr>("hostModule");
        for (auto module : staged->getOps<FModuleOp>())
          if (module.getName() == name) printHosts.push_back(module);
      }
    }
    auto info = csvHosts.front()->getAttrOfType<DictionaryAttr>("goldengate.autocounterHost");
    unsigned addressBits = info.getAs<IntegerAttr>("addressBits").getInt();
    SmallVector<ControlMMIOWidget> widgets;
    SmallVector<ControlMMIORegion> regions;
    if (failed(allocateRocketControlMMIORegions(*staged, addressBits, printHosts, widgets, regions, error)))
      return failure();
    FModuleOp decoder;
    for (auto module : staged->getOps<FModuleOp>())
      if (module.getName() == "GGControlAddressDecode") decoder = module;
    auto actual = decoder ? decoder->getAttrOfType<ArrayAttr>("goldengate.controlRegions") : ArrayAttr();
    if (!actual || actual.size() != regions.size())
      return reject("Rocket CSV driver requires the complete shared MMIO allocation");
    for (auto [i, region] : llvm::enumerate(regions)) {
      auto row = dyn_cast<DictionaryAttr>(actual[i]);
      if (!row || row.getAs<StringAttr>("name") != region.name ||
          !row.getAs<IntegerAttr>("start") || row.getAs<IntegerAttr>("start").getInt() != int64_t(region.start) ||
          !row.getAs<IntegerAttr>("size") || row.getAs<IntegerAttr>("size").getInt() != int64_t(region.size) ||
          !row.getAs<IntegerAttr>("slave") || row.getAs<IntegerAttr>("slave").getInt() != int64_t(i))
        return reject("Rocket CSV driver allocation differs from the live platform");
    }
    std::string fragment;
    if (failed(prepareAutoCounterBridgeHeader(*staged, csvHosts, regions, fragment, error))) return failure();
    OpBuilder b(circuit.getContext());
    auto annotations = staged->getOperation()->getAttrOfType<ArrayAttr>("rawAnnotations");
    SmallVector<Attribute> updated(annotations.begin(), annotations.end());
    bool found = false;
    for (auto &attr : updated) {
      auto row = dyn_cast<DictionaryAttr>(attr);
      if (!row || row.getAs<StringAttr>("class") != AnnotationClasses::OutputFile ||
          row.getAs<StringAttr>("fileSuffix") != ".const.h") continue;
      auto body = row.getAs<StringAttr>("body");
      if (found || !body || row.get("goldengate.autocounterBridgeHeader"))
        return reject("Rocket CSV driver requires one unextended AutoCounter header");
      found = true;
      NamedAttrList next(row);
      next.set("body", b.getStringAttr(body.getValue().str() + fragment));
      next.set("goldengate.autocounterBridgeHeader", b.getBoolAttr(true));
      attr = next.getDictionary(circuit.getContext());
    }
    if (!found) return reject("Rocket CSV driver interface header is missing");
    staged->getOperation()->setAttr("rawAnnotations", b.getArrayAttr(updated));
  }
  SmallVector<FModuleOp> assertionHosts;
  if (failed(discoverBoundAssertionBridgeHosts(*staged, assertionHosts, error))) return failure();
  if (!assertionHosts.empty()) {
    SmallVector<FModuleOp> printHosts;
    if (printWrapper) {
      auto rows = printWrapper->getAttrOfType<ArrayAttr>("goldengate.printHostBindings");
      for (auto attr : rows) {
        auto row = cast<DictionaryAttr>(attr);
        auto name = row.getAs<StringAttr>("hostModule");
        for (auto module : staged->getOps<FModuleOp>())
          if (module.getName() == name) printHosts.push_back(module);
      }
    }
    auto info = assertionHosts.front()->getAttrOfType<DictionaryAttr>("goldengate.assertionHost");
    unsigned addressBits = info.getAs<IntegerAttr>("addressBits").getInt();
    SmallVector<ControlMMIOWidget> widgets;
    SmallVector<ControlMMIORegion> regions;
    if (failed(allocateRocketControlMMIORegions(*staged, addressBits, printHosts, widgets, regions, error)))
      return failure();
    FModuleOp decoder;
    for (auto module : staged->getOps<FModuleOp>())
      if (module.getName() == "GGControlAddressDecode") decoder = module;
    auto actual = decoder ? decoder->getAttrOfType<ArrayAttr>("goldengate.controlRegions") : ArrayAttr();
    if (!actual || actual.size() != regions.size())
      return reject("Rocket Assertion driver requires the complete shared MMIO allocation");
    for (auto [i, region] : llvm::enumerate(regions)) {
      auto row = dyn_cast<DictionaryAttr>(actual[i]);
      if (!row || row.getAs<StringAttr>("name") != region.name ||
          !row.getAs<IntegerAttr>("start") || row.getAs<IntegerAttr>("start").getInt() != int64_t(region.start) ||
          !row.getAs<IntegerAttr>("size") || row.getAs<IntegerAttr>("size").getInt() != int64_t(region.size) ||
          !row.getAs<IntegerAttr>("slave") || row.getAs<IntegerAttr>("slave").getInt() != int64_t(i))
        return reject("Rocket Assertion driver allocation differs from the live platform");
    }
    std::string fragment;
    if (failed(prepareAssertionBridgeHeader(*staged, assertionHosts, regions, fragment, error))) return failure();
    OpBuilder b(circuit.getContext());
    auto annotations = staged->getOperation()->getAttrOfType<ArrayAttr>("rawAnnotations");
    SmallVector<Attribute> updated(annotations.begin(), annotations.end());
    bool found = false;
    for (auto &attr : updated) {
      auto row = dyn_cast<DictionaryAttr>(attr);
      if (!row || row.getAs<StringAttr>("class") != AnnotationClasses::OutputFile ||
          row.getAs<StringAttr>("fileSuffix") != ".const.h") continue;
      auto body = row.getAs<StringAttr>("body");
      if (found || !body || row.get("goldengate.assertionBridgeHeader"))
        return reject("Rocket Assertion driver requires one unextended Assertion header");
      found = true;
      NamedAttrList next(row);
      next.set("body", b.getStringAttr(body.getValue().str() + fragment));
      next.set("goldengate.assertionBridgeHeader", b.getBoolAttr(true));
      attr = next.getDictionary(circuit.getContext());
    }
    if (!found) return reject("Rocket Assertion driver interface header is missing");
    staged->getOperation()->setAttr("rawAnnotations", b.getArrayAttr(updated));
  }
  // SimpleNIC constructor stream indices belong to the shared CPU catalog.
  // Validate that catalog before publishing the NIC fragment, in the same
  // transaction as every other widget. The emitter checks the actual live
  // duplex transports, bank allocation and retained bridge identity.
  if (hasNIC && failed(prepareNICHeader(*staged, error))) {
    error = "SimpleNIC driver header: " + error; return failure();
  }
  if (llvm::any_of(raw, [](Attribute attr) {
        auto row = dyn_cast<DictionaryAttr>(attr);
        return row && row.getAs<StringAttr>("class") == AnnotationClasses::BridgeIO &&
            row.getAs<StringAttr>("widgetClass") ==
                "firechip.goldengateimplementations.CTCBridgeModule";
      }) && failed(prepareCTCDriverHeader(*staged, error)))
    return failure();
  // This final emitter can still reject a stale memory allocation. Even such
  // a late failure must leave the original interface header and archive intact.
  if (hasMemory && failed(prepareFASEDHeader(*staged, error))) return failure();
  circuit->setAttr("rawAnnotations", staged->getOperation()->getAttr("rawAnnotations"));
  return success();
}
