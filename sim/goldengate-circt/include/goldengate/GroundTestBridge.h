// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include "llvm/ADT/StringRef.h"
#include <string>
namespace goldengate {
// Rebuild the fixed source-derived bank privately and compare its complete
// executable definition, ports and register metadata. Read-only on all paths.
mlir::LogicalResult validateGroundTestBridgeDefinition(
    circt::firrtl::CircuitOp circuit, circt::firrtl::FModuleOp bank,
    std::string &error);
// Consume the single success PipeChannel and implement GroundTestBridgeModule,
// including Widget.genROReg's unreset, writable readback register. The caller
// supplies the active pre-LoadMem boundary; other ports/annotations transfer.
mlir::LogicalResult addGroundTestBridge(circt::firrtl::CircuitOp circuit,
                                      llvm::StringRef inputName,
                                      std::string &error);
}
