// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Read-only complete engine/constructor/host-clock and original FAME channel
// validation, shared by CPU-buffered and raw FPGA-managed stream consumers.
// Check payload/valid and self-excluded ready against actual original endpoint
// identities, not marker metadata. Preserve result and caller IR on failure.
mlir::LogicalResult validateCospikeBridge(circt::firrtl::CircuitOp circuit,
    mlir::DictionaryAttr bridge, unsigned constructorIndex,
    circt::firrtl::FModuleOp &result, std::string &error);
}
