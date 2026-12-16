// See LICENSE for license details.
#include "goldengate/FASEDControlBanks.h"
#include "goldengate/FASEDGeometry.h"
#include "goldengate/FASEDDRAMProfile.h"
#include "goldengate/FASEDFRFCFSMMIO.h"
#include "goldengate/FASEDLatencyRegisters.h"
#include "goldengate/FASEDRequestLimits.h"
#include "goldengate/FASEDFunctionalModelRegister.h"
#include "goldengate/FASEDResponseErrors.h"
#include "goldengate/FASEDStatistics.h"
#include "goldengate/FASEDHistograms.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/SymbolTable.h"
#include "mlir/IR/Verifier.h"
#include "llvm/ADT/StringSet.h"
using namespace mlir;
using namespace circt::firrtl;

LogicalResult goldengate::materializeFASEDControlBanks(
    CircuitOp circuit, SmallVectorImpl<FASEDControlBanks> &result,
    std::string &error) {
  auto reject = [&](llvm::StringRef why) { error = why.str(); return failure(); };
  SmallVector<DictionaryAttr> constructors;
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (raw) for (auto attr : raw) if (auto row = dyn_cast<DictionaryAttr>(attr)) {
    auto cls = row.getAs<StringAttr>("class"), widget = row.getAs<StringAttr>("widgetClass");
    if (cls && cls.getValue() == "firesim.lib.bridgeutils.BridgeIOAnnotation" &&
        widget && widget.getValue() == "midas.models.FASEDMemoryTimingModel")
      constructors.push_back(row);
  }
  if (constructors.empty()) return reject("FASED control banks need retained BridgeIO constructors");
  bool explicitLatencyPipe;
  if (failed(getExplicitFASEDLatencyPipe(circuit, explicitLatencyPipe, error))) return failure();
  auto capacityRaw = circuit->getAttr("goldengate.fasedBaseCapacity");
  auto capacity = dyn_cast_or_null<IntegerAttr>(capacityRaw);
  if (capacityRaw && (!capacity || isa<BoolAttr>(capacityRaw) ||
      capacity.getValue().getBitWidth() > 64 ||
      (capacity.getInt() != 16 && capacity.getInt() != 32)))
    return reject("FASED control banks need an integer base capacity 16 or 32");
  auto profileRaw = circuit->getAttr("goldengate.fasedDRAMProfile");
  auto profile = dyn_cast_or_null<StringAttr>(profileRaw);
  if (profileRaw && (!profile ||
      (profile.getValue() != "fcfs" && profile.getValue() != "fcfs-llc" &&
       profile.getValue() != "frfcfs" && profile.getValue() != "frfcfs-llc")))
    return reject("FASED control banks need a validated DDR profile");
  if (profile && capacity && capacity.getInt() != getFASEDDRAMBaseCapacity(circuit))
    return reject("FASED control bank capacity conflicts with the selected DDR profile");
  bool dram = isFASEDLatencyPipeLLC(circuit) || circuit->hasAttr("goldengate.fasedDRAMProfile") ||
              (!explicitLatencyPipe && capacity && capacity.getInt() == 32);
  auto *ctx = circuit.getContext(); OpBuilder b(ctx); auto loc = circuit.getLoc();
  SmallVector<OwningOpRef<ModuleOp>> staged;
  SmallVector<FASEDControlBanks> plans;
  SmallVector<FModuleOp> modules;
  llvm::StringSet<> names;
  for (auto module : circuit.getOps<FModuleLike>()) names.insert(module.getModuleName());
  for (auto [index, constructor] : llvm::enumerate(constructors)) {
    OwningOpRef<ModuleOp> root = ModuleOp::create(loc);
    b.setInsertionPointToStart(root->getBody());
    auto scope = b.create<CircuitOp>(loc, b.getStringAttr("FASEDControlBanks"));
    scope->setAttrs(circuit->getAttrDictionary()); scope.setName("FASEDControlBanks");
    scope->setAttr("rawAnnotations", b.getArrayAttr({constructor}));
    b.setInsertionPointToStart(scope.getBodyBlock());
    auto top = b.create<FModuleOp>(loc, b.getStringAttr("FASEDControlBanks"),
        ConventionAttr::get(ctx, Convention::Internal), ArrayRef<PortInfo>{});
    auto key = constructor.getAs<DictionaryAttr>("widgetConstructorKey");
    if (!key || !validFASEDGeometry(getFASEDGeometry(scope)))
      return reject("FASED control banks require valid per-model constructor geometry");
    // Validate maxFlight even for DDR banks, which have no programmable limit
    // words. Never let a malformed later constructor publish earlier banks.
    unsigned limit, width;
    if (failed(getFASEDRequestLimitProfile(scope, limit, width, error))) return failure();
    FASEDControlBanks plan;
    if (dram) {
      if (failed(materializeFASEDFRFCFSMMIO(scope, plan.dram, error))) return failure();
    } else if (failed(materializeFASEDLatencyRegisters(scope, plan.latency, error)) ||
        failed(materializeFASEDRequestLimits(scope, plan.requestLimits, error)) ||
        failed(materializeFASEDFunctionalModelRegister(scope, plan.functionalModel, error)) ||
        failed(materializeFASEDResponseErrors(scope, plan.responseErrors, error)) ||
        failed(materializeFASEDStatistics(scope, plan.statistics, error)) ||
        failed(materializeFASEDHistograms(scope, plan.histograms, error))) return failure();
    if (failed(verify(*root))) return reject("FASED control bank staging produced invalid FIRRTL");
    for (auto module : scope.getOps<FModuleOp>()) if (module != top) {
      auto name = indexedFASEDName(module.getName(), index);
      if (!names.insert(name).second) return reject("FASED control bank symbol already exists");
      SymbolTable::setSymbolName(module, name);
      if (constructors.size() > 1) {
        module->setAttr("goldengate.fasedModelIndex", b.getI32IntegerAttr(index));
        module->setAttr("goldengate.bridgeConstructor", key);
      }
      modules.push_back(module);
    }
    plans.push_back(plan); staged.push_back(std::move(root));
  }
  // No rejection paths remain: ownership and the public result move together.
  for (auto module : modules)
    module->moveBefore(circuit.getBodyBlock(), circuit.getBodyBlock()->end());
  result.assign(plans.begin(), plans.end());
  return success();
}
