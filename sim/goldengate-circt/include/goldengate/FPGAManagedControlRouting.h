// See LICENSE for license details.
#pragma once
#include "goldengate/FPGAManagedControlRouter.h"
#include "goldengate/ControlWidgetWrites.h"
namespace goldengate {
struct FPGAManagedControlRoutingOptions {
  std::string wrapperName = "GGFPGAManagedControlWrapper";
  std::string masterPort = "control";
  std::string unboundPrefix = "control_unbound_";
  bool allowUnbound = false;
};
// Rebuild the router and its error endpoint privately and compare complete
// implemented definitions, not just marker metadata. Preserve output on error;
// returned region names borrow context-owned strings.
mlir::LogicalResult validateFPGAManagedControlRouter(
    circt::firrtl::CircuitOp circuit, circt::firrtl::FModuleOp router,
    FPGAManagedControlRouterOptions &options,
    llvm::SmallVectorImpl<ControlMMIORegion> &regions, std::string &error);
// Connect full typed widget control ports to allocated router slaves. Default
// requires every region. An explicitly partial intermediate stage exposes one
// full typed port for every unbound slave; it never terminates those lanes.
// Preserve existing module bodies and literal constructor/clock/header text.
// Stage and verify before publishing a wrapper, annotations and circuit name.
mlir::LogicalResult attachFPGAManagedControlRouter(
    circt::firrtl::CircuitOp circuit, circt::firrtl::FModuleOp router,
    llvm::ArrayRef<ControlWidgetPort> widgets,
    const FPGAManagedControlRoutingOptions &options,
    circt::firrtl::FModuleOp &wrapper, std::string &error);
// Check exact current SSA and unique active reachability before driver use.
// Complete platform driver emission must set requireComplete=true. Selected
// intermediate-stage consumers may validate explicit unbound ports instead.
mlir::LogicalResult validateFPGAManagedControlRouting(
    circt::firrtl::CircuitOp circuit, circt::firrtl::FModuleOp wrapper,
    bool requireComplete, std::string &error);
}
