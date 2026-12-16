// See LICENSE for license details.
#pragma once
#include "goldengate/FASEDModels.h"
#include <string>

namespace goldengate {

// Retained BridgeIO order defines model identity, independently of memory
// region sharing. Historical standalone catalog fixtures default to one model.
inline unsigned getFASEDControlModelCount(circt::firrtl::CircuitOp circuit) {
  unsigned count = 0;
  if (auto raw = circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations"))
    for (auto attr : raw) if (auto row = mlir::dyn_cast<mlir::DictionaryAttr>(attr)) {
      auto cls = row.getAs<mlir::StringAttr>("class");
      auto widget = row.getAs<mlir::StringAttr>("widgetClass");
      count += cls && cls.getValue() == "firesim.lib.bridgeutils.BridgeIOAnnotation" &&
               widget && widget.getValue() == "midas.models.FASEDMemoryTimingModel";
    }
  return count ? count : 1;
}
inline mlir::LogicalResult validateFASEDControlBankIdentity(
    circt::firrtl::CircuitOp circuit, llvm::StringRef name, unsigned index,
    unsigned count, std::string &error) {
  if (count == 1) return mlir::success();
  mlir::DictionaryAttr constructor;
  unsigned ordinal = 0;
  if (auto raw = circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations"))
    for (auto attr : raw) if (auto row = mlir::dyn_cast<mlir::DictionaryAttr>(attr)) {
      auto cls = row.getAs<mlir::StringAttr>("class"), widget = row.getAs<mlir::StringAttr>("widgetClass");
      if (cls && cls.getValue() == "firesim.lib.bridgeutils.BridgeIOAnnotation" &&
          widget && widget.getValue() == "midas.models.FASEDMemoryTimingModel" && ordinal++ == index)
        constructor = row.getAs<mlir::DictionaryAttr>("widgetConstructorKey");
    }
  for (auto module : circuit.getOps<circt::firrtl::FModuleOp>())
    if (module.getName() == name) {
      auto ordinal = module->getAttrOfType<mlir::IntegerAttr>("goldengate.fasedModelIndex");
      if (constructor && ordinal && !mlir::isa<mlir::BoolAttr>(ordinal) &&
          ordinal.getValue().getBitWidth() <= 64 && ordinal.getInt() == index &&
          module->getAttrOfType<mlir::DictionaryAttr>("goldengate.bridgeConstructor") == constructor)
        return mlir::success();
    }
  error = "FASED control bank identity differs from retained constructor order";
  return mlir::failure();
}
struct FASEDControlBanks {
  circt::firrtl::FModuleOp dram, latency, requestLimits, functionalModel,
      responseErrors, statistics, histograms;
};
// Materialize independent, constructor-sized control state for every FASED
// model. Build and validate all banks in staging circuits before publishing any
// module or result. Single-model names, operation order and register behavior
// retain the legacy ABI. Multiple-model banks carry their constructor identity.
mlir::LogicalResult materializeFASEDControlBanks(
    circt::firrtl::CircuitOp circuit,
    llvm::SmallVectorImpl<FASEDControlBanks> &banks, std::string &error);
}
