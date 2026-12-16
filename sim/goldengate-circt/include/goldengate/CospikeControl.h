// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include "mlir/IR/OwningOpRef.h"
#include "llvm/ADT/SmallVector.h"
#include <string>
namespace goldengate {
// Original Cospike genCRFile has zero software registers, a real empty MCRFile
// control endpoint, and Widget.memRegionSize == 2 (source log2Up(0) == 1).
// Build the complete transport without changing a caller circuit. Preserve the
// output on invalid geometry/name. All source empty-Vec observations remain
// invalid, while captured-request flags, IDs and ready signals are implemented.
mlir::LogicalResult buildCospikeEmptyControl(mlir::MLIRContext &context,
    mlir::Location location,unsigned addressBits,unsigned idBits,
    llvm::StringRef name,unsigned widgetIndex,
    mlir::OwningOpRef<circt::firrtl::FModuleOp> &result,std::string &error);
struct CospikeControlEntry {
  circt::firrtl::FModuleOp adapter;
  mlir::StringAttr widgetName, portName;
  unsigned addressBits, idBits;
};
// Constructor-ordered exact empty transport definitions, including the source
// zero-register/two-byte geometry. Allocation may query before global routing.
// Reject orphan, missing, changed or noncanonical adapters; preserve output.
mlir::LogicalResult discoverCospikeControls(circt::firrtl::CircuitOp circuit,
    llvm::SmallVectorImpl<CospikeControlEntry> &result,std::string &error);
// Attach independent empty endpoints to the active boundary. Validate/stage all
// constructors and definitions before publishing wrappers or annotations.
mlir::LogicalResult attachCospikeControls(circt::firrtl::CircuitOp circuit,
    unsigned addressBits,unsigned idBits,std::string &error);
// Before global dispatch, prove each named full Nasti input reaches the exact
// constructor's live, host-clocked endpoint through unique forwarding.
mlir::LogicalResult validateCospikeControlInput(circt::firrtl::CircuitOp circuit,
    circt::firrtl::FModuleOp source,const CospikeControlEntry &entry,
    std::string &error);
// Validate exact live allocated CPU AW/W/B/AR/R routes before emitting a driver.
mlir::LogicalResult validateCospikeCPUControls(circt::firrtl::CircuitOp circuit,
    std::string &error);

}
