// See LICENSE for license details.
#ifndef GOLDENGATE_FIRRTL_MODULE_EQUIVALENCE_H
#define GOLDENGATE_FIRRTL_MODULE_EQUIVALENCE_H

#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include "mlir/IR/OperationSupport.h"
#include "mlir/IR/OwningOpRef.h"

namespace goldengate {
/// Compare complete definitions without modifying either input. FIRRTL's
/// parser adds an empty module parameter array when the builder omitted it.
/// Only those two empty spellings and source locations are interchangeable;
/// nonempty parameters and every other attribute and SSA operation still match.
inline bool haveEquivalentFIRRTLModuleDefinitions(
    circt::firrtl::FModuleOp actual, circt::firrtl::FModuleOp expected) {
  mlir::OwningOpRef<mlir::Operation *> copy(actual->clone());
  copy->setAttr(circt::firrtl::FModuleLike::getPortLocationsAttrName(),
                expected.getPortLocationsAttr());
  auto actualParameters = actual->getAttr("parameters");
  auto expectedParameters = expected->getAttr("parameters");
  auto empty = [](mlir::Attribute attr) {
    auto array = mlir::dyn_cast_or_null<mlir::ArrayAttr>(attr);
    return !attr || (array && array.empty());
  };
  if (empty(actualParameters) && empty(expectedParameters)) {
    if (expectedParameters)
      copy->setAttr("parameters", expectedParameters);
    else
      copy->removeAttr("parameters");
  }
  return mlir::OperationEquivalence::isEquivalentTo(
      copy.get(), expected, mlir::OperationEquivalence::IgnoreLocations);
}
} // namespace goldengate
#endif
