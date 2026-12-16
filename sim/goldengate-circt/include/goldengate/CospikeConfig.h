// See LICENSE for license details.
#pragma once
#include "mlir/IR/BuiltinAttributes.h"
#include "llvm/ADT/SmallVector.h"
#include <cstdint>
#include <limits>
#include <string>
#include <utility>

namespace goldengate {
// CospikeBridge.scala derives stream geometry from the original TraceBundle.
// Only fields used by the token engine are validated here. The complete cfg and
// hart identity remain in the constructor for subsequent driver validation.
struct CospikeConfig {
  unsigned retireWidth = 0, iaddrWidth = 0, insnWidth = 0, causeWidth = 0,
           tvalWidth = 0, wdataWidth = 0;
  unsigned paddedPC = 0, paddedInsn = 0, paddedCause = 0, paddedWdata = 0;
  unsigned maxTraceBits = 0, tracesPerBeat = 0, bitsPerTrace = 0, arms = 0;
  bool hasWdata = false;
  llvm::SmallVector<std::string> names;
  llvm::SmallVector<unsigned> widths;
  static std::string lane(unsigned n, llvm::StringRef field) {
    return "tiletrace_trace_retiredinsns_" + std::to_string(n) + "_" + field.str();
  }
  bool parse(mlir::DictionaryAttr key) {
    *this = CospikeConfig();
    if (!key || key.getAs<mlir::StringAttr>("class") != "firechip.bridgeinterfaces.CospikeBridgeParams") return false;
    auto bundle = key.getAs<mlir::DictionaryAttr>("widths");
    if (!bundle) return false;
    auto width = [&](llvm::StringRef name, unsigned &out) {
      auto attr = bundle.getAs<mlir::IntegerAttr>(name);
      if (!attr || attr.getValue().getBitWidth() > 64 || attr.getInt() < 0 ||
          uint64_t(attr.getInt()) > std::numeric_limits<int>::max()) return false;
      out = attr.getInt(); return true;
    };
    if (!width("retireWidth", retireWidth) || !retireWidth ||
        !width("iaddrWidth", iaddrWidth) || !width("insnWidth", insnWidth) ||
        !width("causeWidth", causeWidth) || !width("tvalWidth", tvalWidth)) return false;
    auto data = bundle.get("wdataWidth");
    hasWdata = data && !mlir::isa<mlir::UnitAttr>(data);
    if (hasWdata && !width("wdataWidth", wdataWidth)) return false;
    auto rounded = [](unsigned n) -> uint64_t { return (uint64_t(n) + 7) / 8 * 8; };
    uint64_t recordBits = 96 + rounded(iaddrWidth) + rounded(insnWidth) +
                          rounded(causeWidth) + rounded(wdataWidth);
    if (recordBits > 512) return false;
    maxTraceBits = recordBits;
    tracesPerBeat = 512 / maxTraceBits;
    bitsPerTrace = rounded(512 / tracesPerBeat);
    // Preserve both strict source requires, including the rounding case where
    // three padded records would exceed a 512-bit stream token.
    if (maxTraceBits >= bitsPerTrace || uint64_t(bitsPerTrace) * tracesPerBeat > 512) return false;
    paddedPC = rounded(iaddrWidth); paddedInsn = rounded(insnWidth);
    paddedCause = rounded(causeWidth); paddedWdata = rounded(wdataWidth);
    arms = (uint64_t(retireWidth) + tracesPerBeat - 1) / tracesPerBeat;
    auto add = [&](std::string name, unsigned w) { names.push_back(std::move(name)); widths.push_back(w); };
    add("tiletrace_reset", 1);
    for (unsigned n = 0; n < retireWidth; ++n) {
      for (auto field : {std::pair<llvm::StringRef, unsigned>{"valid", 1},
                        {"iaddr", iaddrWidth}, {"insn", insnWidth}, {"priv", 3},
                        {"exception", 1}, {"interrupt", 1}, {"cause", causeWidth}, {"tval", tvalWidth}}) {
        add(lane(n, field.first), field.second);
        if (field.first == "insn" && hasWdata) add(lane(n, "wdata"), wdataWidth);
      }
    }
    add("tiletrace_trace_time", 64);
    return true;
  }
};
}
