// See LICENSE for license details.
// FPGATop registration order and HasWidgets' complete control address map.
#include "goldengate/FPGAManagedControl.h"
#include "goldengate/FPGAManagedBridgeCatalog.h"
#include "goldengate/FPGAManagedControlRouting.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/CospikeValidation.h"
#include "goldengate/TargetUtils.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "llvm/ADT/StringSet.h"
#include <map>

using namespace mlir;
using namespace circt::firrtl;

namespace {
FModuleOp find(CircuitOp circuit, StringRef name) {
  for (auto module : circuit.getOps<FModuleOp>()) if (module.getName() == name) return module;
  return {};
}

// Select the intact raw source boundary beneath the binding wrappers without
// changing circuit identity. Original FAME channels and their scalar-clock
// targets must remain resolvable during complete raw producer validation.
LogicalResult sourceCatalog(CircuitOp circuit, FModuleOp engine,
    SmallVectorImpl<goldengate::FPGAManagedBridgeSource> &sources,
    goldengate::FPGAManagedStreamEngineParameters &parameters, std::string &error) {
  if (!engine) return goldengate::deriveFPGAManagedBridgeSources(circuit, sources, error);
  if (failed(goldengate::validateFPGAManagedStreamEngineBinding(circuit, engine, parameters, error))) return failure();
  if (parameters.peerToPeer) { error = "ordinary FPGA control allocation cannot consume a peer engine"; return failure(); }
  auto wrapper = find(circuit, engine.getName().str() + "Wrapper");
  auto binding = wrapper ? wrapper->getAttrOfType<DictionaryAttr>("goldengate.fpgaManagedStreamBinding") : DictionaryAttr{};
  auto source = binding ? binding.getAs<StringAttr>("sourceModule") : StringAttr{};
  auto ports = binding ? binding.getAs<ArrayAttr>("sourcePorts") : ArrayAttr{};
  if (!source || !ports || !find(circuit, source.getValue())) {
    error = "FPGA control allocation needs the retained raw source boundary"; return failure();
  }
  if (failed(goldengate::deriveFPGAManagedBridgeSources(circuit, sources, error, source.getValue()))) return failure();
  if (sources.size() != parameters.sources.size() || sources.size() != ports.size()) {
    error = "FPGA control allocation differs from the complete ordinary source list"; return failure();
  }
  for (unsigned i = 0; i < sources.size(); ++i) {
    auto port = dyn_cast<StringAttr>(ports[i]);
    auto &expected = sources[i].parameters; auto &actual = parameters.sources[i];
    if (!port || port.getValue() != sources[i].portName || expected.name != actual.name ||
        expected.depth != actual.depth || expected.widthBytes != actual.widthBytes) {
      error = "FPGA control allocation source order, port or geometry differs from hardware"; return failure();
    }
  }
  return success();
}
} // namespace

LogicalResult goldengate::deriveFPGAManagedControlMMIOCatalog(CircuitOp circuit,
    FModuleOp engine, SmallVectorImpl<ControlMMIOWidget> &widgets, std::string &error) {
  auto reject = [&](StringRef why) { error = why.str(); return failure(); };
  unsigned engines = 0;
  for (auto module : circuit.getOps<FModuleLike>()) {
    auto name = module.getModuleName();
    if (name == "GGCPUStreamRead" || name == "GGCPUStreamWrite" ||
        name == "GGCPUStreamCountBank" || name == "GGCPUStreamMCRFile")
      return reject("ordinary FPGA control allocation cannot contain CPU-managed stream banks");
    if (module->hasAttr("goldengate.fpgaManagedStreamEngine")) {
      if (!engine || module.getOperation() != engine.getOperation())
        return reject("ordinary FPGA control allocation has an extra or unselected engine");
      ++engines;
    }
  }
  if (engines != unsigned(bool(engine))) return reject("ordinary FPGA control allocation engine is missing");
  SmallVector<FPGAManagedBridgeSource> sources;
  FPGAManagedStreamEngineParameters parameters;
  if (failed(sourceCatalog(circuit, engine, sources, parameters, error))) return failure();
  if (bool(engine) != !sources.empty()) return reject("ordinary FPGA control allocation omitted its source engine");

  // Reuse the complete register-bank checks. Raw Print hosts have no queue
  // registry and are added separately below; no CPU queue is fabricated.
  SmallVector<ControlMMIOWidget> base;
  if (failed(deriveRocketControlMMIOCatalog(circuit, {}, base, error))) return failure();
  std::map<std::string, ControlMMIOWidget> pending;
  for (auto widget : base) if (!pending.emplace(widget.name.str(), widget).second)
    return reject("FPGA control catalog has duplicate implemented widget banks");
  SmallVector<ControlMMIOWidget> result;
  auto take = [&](StringRef name) {
    auto it = pending.find(name.str());
    if (it == pending.end()) { error = "FPGA control catalog has no implemented bank for " + name.str(); return failure(); }
    result.push_back(it->second); pending.erase(it); return success();
  };
  if (failed(take("SimulationMaster_0"))) return failure();
  OpBuilder b(circuit.getContext()); std::map<std::string, unsigned> indices;
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!raw) return reject("FPGA control catalog needs retained bridge registration order");
  for (auto attr : raw) {
    auto row = dyn_cast<DictionaryAttr>(attr);
    if (!row) return reject("FPGA control catalog requires dictionary annotations");
    if (row.getAs<StringAttr>("class") != AnnotationClasses::BridgeIO) continue;
    auto widget = row.getAs<StringAttr>("widgetClass");
    if (!widget) return reject("FPGA control catalog bridge has no widget class");
    StringRef cls = widget.getValue(); cls = cls.drop_front(cls.rfind('.') + 1);
    unsigned index = indices[cls.str()]++;
    auto name = b.getStringAttr(cls.str() + "_" + std::to_string(index));
    if (widget == AnnotationClasses::PrintBridgeModule) {
      auto target = row.getAs<StringAttr>("target");
      auto resolved = target ? resolveAnnotationTarget(circuit, target.getValue(), error) : std::nullopt;
      auto host = resolved ? dyn_cast<FModuleOp>(resolved->module.getOperation()) : FModuleOp{};
      auto info = host ? host->getAttrOfType<DictionaryAttr>("goldengate.printHost") : DictionaryAttr{};
      auto config = info ? info.getAs<StringAttr>("configModule") : StringAttr{};
      auto mcr = info ? info.getAs<StringAttr>("mcrModule") : StringAttr{};
      ControlMMIOWidget descriptor;
      if (!host || host.getNumPorts() != 12 || !config || !mcr)
        return reject("FPGA Print control catalog needs a complete raw host bank identity");
      if (failed(deriveControlMMIOWidget(circuit, name.getValue(), mcr.getValue(), {config.getValue()}, descriptor, error))) return failure();
      if (descriptor.registerCount != 6) return reject("FPGA Print control catalog needs six implemented words");
      result.push_back(descriptor);
    } else if (widget == "firechip.goldengateimplementations.CospikeBridgeModule") {
      // Zero software registers still own the original two-byte empty MCR region.
      FModuleOp producer;
      if (failed(validateCospikeBridge(circuit, row, index, producer, error)) ||
          failed(take(name.getValue()))) return failure();
    } else if (failed(take(name.getValue()))) return failure();
  }
  if (pending.count("LoadMemWidget_0") && failed(take("LoadMemWidget_0"))) return failure();
  if (!pending.empty()) return reject("FPGA control catalog would omit a materialized widget bank");
  if (engine) {
    auto name = b.getStringAttr("FPGAManagedStreamEngine_0");
    ControlMMIOWidget descriptor;
    std::string mcr = parameters.moduleName + "MCRFile", bank = parameters.moduleName + "Bank";
    if (failed(deriveControlMMIOWidget(circuit, name.getValue(), mcr, {bank}, descriptor, error))) return failure();
    if (descriptor.registerCount != 7 * sources.size()) return reject("FPGA control catalog engine word count differs from its sources");
    result.push_back(descriptor);
  }
  widgets.assign(result.begin(), result.end()); return success();
}

LogicalResult goldengate::allocateFPGAManagedControlMMIORegions(CircuitOp circuit,
    FModuleOp engine, unsigned addressBits, SmallVectorImpl<ControlMMIOWidget> &widgets,
    SmallVectorImpl<ControlMMIORegion> &regions, std::string &error) {
  SmallVector<ControlMMIOWidget> catalog;
  if (failed(deriveFPGAManagedControlMMIOCatalog(circuit, engine, catalog, error))) return failure();
  if (engine) {
    auto info = engine->getAttrOfType<DictionaryAttr>("goldengate.fpgaManagedStreamEngine");
    auto bits = info ? info.getAs<IntegerAttr>("controlAddressBits") : IntegerAttr{};
    if (!bits || bits.getInt() != addressBits) {
      error = "FPGA control address width differs from its implemented engine"; return failure();
    }
  }
  SmallVector<ControlMMIORegion> allocated;
  if (failed(allocateControlMMIORegions(addressBits, catalog, allocated, error))) return failure();
  widgets.assign(catalog.begin(), catalog.end()); regions.assign(allocated.begin(), allocated.end());
  return success();
}

LogicalResult goldengate::validateFPGAManagedPlatformControl(CircuitOp c,
    FModuleOp control,FModuleOp engine,FPGAManagedControlRouterOptions &options,
    SmallVectorImpl<ControlMMIOWidget> &widgets,
    SmallVectorImpl<ControlMMIORegion> &regions,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(failed(validateFPGAManagedControlRouting(c,control,true,error)))return failure();
  auto info=control->getAttrOfType<DictionaryAttr>("goldengate.fpgaManagedControlRouting");
  auto router=find(c,info.getAs<StringAttr>("routerModule").getValue());
  FPGAManagedControlRouterOptions geometry;SmallVector<ControlMMIORegion> actual;
  if(failed(validateFPGAManagedControlRouter(c,router,geometry,actual,error)))return failure();
  if(engine) {
    FPGAManagedStreamEngineParameters streams;
    if(failed(validateFPGAManagedStreamEngineBinding(c,engine,streams,error)))return failure();
    if(streams.peerToPeer||streams.sources.empty()||!streams.sinks.empty()||
        geometry.addressBits!=streams.controlAddressBits||geometry.idBits!=streams.controlIDBits)
      return reject("FPGA platform control differs from its ordinary outgoing stream engine");
  } else {
    for(auto module:c.getOps<FModuleOp>())
      if(module->hasAttr("goldengate.fpgaManagedStreamEngine")||
          module->hasAttr("goldengate.fpgaManagedFabric")||
          module->hasAttr("goldengate.fpgaManagedStreamBinding"))
        return reject("engine-free FPGA platform contains an unselected stream engine or fabric");
  }
  SmallVector<ControlMMIOWidget> catalog;SmallVector<ControlMMIORegion> allocated;
  if(failed(allocateFPGAManagedControlMMIORegions(c,engine,geometry.addressBits,catalog,allocated,error)))return failure();
  if(actual.size()!=allocated.size())return reject("FPGA platform router omits allocated widgets");
  for(unsigned i=0;i<actual.size();++i)
    if(actual[i].name!=allocated[i].name||actual[i].start!=allocated[i].start||actual[i].size!=allocated[i].size)
      return reject("FPGA platform router differs from the complete live widget allocation");
  options=std::move(geometry);widgets.assign(catalog.begin(),catalog.end());
  regions.assign(allocated.begin(),allocated.end());return success();
}
