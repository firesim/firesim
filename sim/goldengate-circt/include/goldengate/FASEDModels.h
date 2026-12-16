// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
#include <map>
#include <limits>
namespace goldengate {
inline std::string indexedFASEDName(llvm::StringRef name, unsigned index) {
  return name.str() + (index ? "_" + std::to_string(index) : "");
}

// Verify a complete constructor-ordered engine set. Standalone functional
// fixtures without BridgeIO metadata retain their original one-engine contract.
inline mlir::LogicalResult getFASEDModelCount(circt::firrtl::CircuitOp circuit,
    unsigned &count, std::string &error) {
  using namespace mlir; using namespace circt::firrtl;
  auto reject = [&]() { error="FASED engines must match the complete retained constructor order"; return failure(); };
  SmallVector<DictionaryAttr> constructors;
  if (auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations"))
    for (auto a:raw) if (auto d=dyn_cast<DictionaryAttr>(a))
      if (d.getAs<StringAttr>("class")=="firesim.lib.bridgeutils.BridgeIOAnnotation" &&
          d.getAs<StringAttr>("widgetClass")=="midas.models.FASEDMemoryTimingModel")
        constructors.push_back(d.getAs<DictionaryAttr>("widgetConstructorKey"));
  std::map<unsigned,FModuleOp> engines;
  for (auto module:circuit.getOps<FModuleOp>()) {
    auto name=module.getName(); unsigned index=0;
    if (name!="GGFASEDTokenEngine") {
      if (!name.consume_front("GGFASEDTokenEngine_")) continue;
      if (name.empty() || name.getAsInteger(10,index) || !index || name!=std::to_string(index)) return reject();
    }
    if (!engines.emplace(index,module).second) return reject();
  }
  if (engines.empty() || (constructors.empty() && engines.size()!=1) || engines.size()>std::numeric_limits<unsigned>::max() ||
      (!constructors.empty() && constructors.size()!=engines.size())) return reject();
  unsigned expected=0;
  for (auto [index,module]:engines) {
    if (index!=expected++) return reject();
    auto key=module->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor");
    if (!constructors.empty() && (!key || key!=constructors[index])) return reject();
    if (engines.size()>1) {
      auto id=module->getAttrOfType<IntegerAttr>("goldengate.fasedModelIndex");
      if (!id || isa<BoolAttr>(id) || id.getValue().getBitWidth()>64 || id.getInt()!=index) return reject();
    }
  }
  count=engines.size(); return success();
}

}
