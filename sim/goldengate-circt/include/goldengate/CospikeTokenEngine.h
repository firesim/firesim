// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include "mlir/IR/OwningOpRef.h"
#include <string>

namespace goldengate {
// Build the source CospikeBridgeModule HostPort/512-bit stream state machine.
// Keep its target-provided timestamp, reset-masked valid bit, unmasked exception
// and cause observations, byte-rounded record layout and multi-arm scheduling.
// The result is unparented; failure preserves the caller's existing result.
// Boundary attachment, CPU stream storage/allocation and driver generation are
// separate stages and are not provided by this component.
mlir::LogicalResult buildCospikeTokenEngine(mlir::MLIRContext &context,
    mlir::Location location, mlir::DictionaryAttr constructor,
    llvm::StringRef name,
    mlir::OwningOpRef<circt::firrtl::FModuleOp> &result, std::string &error);
}
