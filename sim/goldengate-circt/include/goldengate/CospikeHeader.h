// See LICENSE for license details.
#pragma once
#include "mlir/IR/BuiltinAttributes.h"
#include "mlir/Support/LogicalResult.h"
#include <string>
namespace goldengate {
// Render the original CospikeBridgeModule.genHeader constructor ABI from its
// complete source constructor. Queue/transport identity and allocation are
// supplied by the caller's live IR validation. This pure renderer changes no
// IR and preserves the caller's snippet on every rejection.
mlir::LogicalResult renderCospikeConstructor(mlir::DictionaryAttr constructor,
    unsigned widgetIndex, unsigned streamIndex, std::string &snippet,
    std::string &error);
}
