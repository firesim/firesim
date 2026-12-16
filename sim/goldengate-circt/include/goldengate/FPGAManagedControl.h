// See LICENSE for license details.
#pragma once
#include "goldengate/ControlAddressDecode.h"

namespace goldengate {
struct FPGAManagedControlRouterOptions;
// Revalidate the bound ordinary FPGA source catalog and every materialized
// widget bank. Registration order is SimulationMaster, retained BridgeIO order,
// optional LoadMem, then the ordinary FPGA-managed engine. CPU-managed banks,
// omitted/extra widgets and peer engines reject. Names borrow MLIR attributes.
// Does not imply global dispatch attachment. Read-only; preserve output on error.
mlir::LogicalResult deriveFPGAManagedControlMMIOCatalog(
    circt::firrtl::CircuitOp circuit, circt::firrtl::FModuleOp engine,
    llvm::SmallVectorImpl<ControlMMIOWidget> &widgets, std::string &error);

// Apply original HasWidgets sizing/stable sort to the complete validated
// catalog. Control width must match the bound engine; overflow rejects without
// changing the circuit or either output collection.
mlir::LogicalResult allocateFPGAManagedControlMMIORegions(
    circt::firrtl::CircuitOp circuit, circt::firrtl::FModuleOp engine,
    unsigned addressBits, llvm::SmallVectorImpl<ControlMMIOWidget> &widgets,
    llvm::SmallVectorImpl<ControlMMIORegion> &regions, std::string &error);

// Validate complete live routing against the current widget allocation and
// derive geometry from the actual router. A null engine is valid only for an
// empty ordinary source catalog with no leftover engine/fabric bindings.
// All output collections and options are preserved on failure.
mlir::LogicalResult validateFPGAManagedPlatformControl(
    circt::firrtl::CircuitOp circuit, circt::firrtl::FModuleOp controlWrapper,
    circt::firrtl::FModuleOp engine, FPGAManagedControlRouterOptions &options,
    llvm::SmallVectorImpl<ControlMMIOWidget> &widgets,
    llvm::SmallVectorImpl<ControlMMIORegion> &regions, std::string &error);
} // namespace goldengate
