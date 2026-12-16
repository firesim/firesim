// See LICENSE for license details.
#pragma once
#include "mlir/IR/BuiltinAttributes.h"
#include "llvm/ADT/SmallVector.h"
#include <limits>
#include <string>

namespace goldengate {
// TracerVBridge.scala packs seven retiring instructions per 512-bit beat.
struct TracerVConfig {
  unsigned retireWidth = 0, wdataWidth = 0, iaddrWidth = 0, insnWidth = 0,
           causeWidth = 0, tvalWidth = 0;
  llvm::SmallVector<std::string> names;
  llvm::SmallVector<unsigned> widths;
  unsigned inputs() const { return names.size() - 2; }
  static std::string lane(unsigned index, llvm::StringRef field) {
    return "tiletrace_trace_retiredinsns_" + std::to_string(index) + "_" + field.str();
  }
  static std::string observation(unsigned index, llvm::StringRef field) {
    return field.str() + (index ? "_" + std::to_string(index) : "");
  }
  bool parse(mlir::DictionaryAttr key) {
    retireWidth=0;wdataWidth=0;names.clear();widths.clear();
    if (!key || key.getAs<mlir::StringAttr>("class") != "firechip.bridgeinterfaces.TraceBundleWidths") return false;
    auto width = [&](llvm::StringRef n, unsigned &result, unsigned maximum = std::numeric_limits<int>::max()) {
      auto v = key.getAs<mlir::IntegerAttr>(n);
      if (!v || v.getValue().getBitWidth()>64 || v.getInt()<0 || uint64_t(v.getInt())>maximum) return false;
      result=v.getInt();return true;
    };
    auto retire = key.getAs<mlir::IntegerAttr>("retireWidth");
    if (!retire || retire.getValue().getBitWidth()>64 || retire.getInt() < 1 ||
        retire.getInt()>std::numeric_limits<int>::max() ||
        !width("iaddrWidth",iaddrWidth,63) || !width("insnWidth",insnWidth) ||
        !width("causeWidth",causeWidth) || !width("tvalWidth",tvalWidth)) return false;
    retireWidth = retire.getInt();
    // CIRCT's JSON importer represents an absent Scala Option (null) as UnitAttr.
    bool hasWdata=false;
    if (auto raw = key.get("wdataWidth"); raw && !mlir::isa<mlir::UnitAttr>(raw)) {
      auto data=mlir::dyn_cast<mlir::IntegerAttr>(raw);
      if (!data || data.getValue().getBitWidth()>64 || data.getInt() < 0 || data.getInt() > std::numeric_limits<int>::max()) return false;
      wdataWidth = data.getInt();hasWdata=true;
    }
    auto add = [&](std::string n, unsigned w) { names.push_back(std::move(n)); widths.push_back(w); };
    add("tiletrace_reset",1);
    for (unsigned i=0;i<retireWidth;++i) {
      for (auto field : {std::pair<llvm::StringRef,unsigned>{"valid",1},{"iaddr",iaddrWidth},{"insn",insnWidth},
                        {"priv",3},{"exception",1},{"interrupt",1},{"cause",causeWidth},{"tval",tvalWidth}})
      {
        add(lane(i,field.first),field.second);
        if(field.first=="insn" && hasWdata) add(lane(i,"wdata"),wdataWidth);
      }
    }
    add("tiletrace_trace_time",64);add("triggerCredit",1);add("triggerDebit",1);
    return true;
  }
};
} // namespace goldengate
