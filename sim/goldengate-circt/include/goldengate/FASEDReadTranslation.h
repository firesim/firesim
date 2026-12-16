// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLTypes.h"
#include "mlir/IR/BuiltinAttributes.h"
#include "llvm/Support/MathExtras.h"

namespace goldengate {
// Scheduler drives lookup and retirement; the buffer owns allocation and RAT
// state. This internal boundary disappears when the scheduler is attached.
inline circt::firrtl::BundleType getFASEDReadTranslationType(
    mlir::MLIRContext *ctx, unsigned capacity, unsigned idBits = 4) {
  using namespace circt::firrtl;
  auto field = [&](llvm::StringRef name, unsigned width, bool flip = false) {
    return BundleType::BundleElement{mlir::StringAttr::get(ctx, name), flip,
                                    UIntType::get(ctx, width)};
  };
  unsigned bits = llvm::Log2_64_Ceil(capacity);
  return BundleType::get(ctx, {field("vId", idBits), field("valid", 1),
      field("pId", bits, true), field("ready", 1, true),
      field("freeId", bits), field("freeValid", 1)});
}
} // namespace goldengate
