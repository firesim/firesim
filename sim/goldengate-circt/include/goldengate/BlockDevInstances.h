// See LICENSE for license details.
#pragma once

#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>

namespace goldengate {
inline std::string blockDevBankName(unsigned index) {
  return index ? "GGBlockDevMMIOBank_" + std::to_string(index) : "GGBlockDevMMIOBank";
}

// Assembly gives every completed device except the last a distinct module
// namespace. The last retains the top boundary used by the following passes.
inline std::string blockDevStageName(llvm::StringRef base, unsigned index,
                                     unsigned count) {
  return index + 1 == count ? base.str() : (base + "_device" + std::to_string(index)).str();
}

mlir::LogicalResult isolateBlockDevInstance(circt::firrtl::CircuitOp circuit,
                                           unsigned index, unsigned count,
                                           std::string &error);
}
