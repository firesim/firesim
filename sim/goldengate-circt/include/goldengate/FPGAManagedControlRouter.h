// See LICENSE for license details.
#pragma once
#include "goldengate/ControlAddressDecode.h"
namespace goldengate {
struct FPGAManagedControlRouterOptions {
  std::string moduleName = "GGFPGAManagedControlRouter";
  unsigned addressBits = 12, idBits = 1;
};
// Original NastiRouter with 32-bit data and parameterized address/ID widths.
// One master, one full Nasti slave per allocated region, and an internal
// NastiErrorSlave. Preserves the source's AW route queue, narrow-ID per-tag
// queues, wide-ID split-tag tracking, response arbitration and assertions.
// Does not attach widget ports or retarget the selected circuit top. Validate
// and verify privately, then publish new definitions; preserve output on error.
mlir::LogicalResult materializeFPGAManagedControlRouter(
    circt::firrtl::CircuitOp circuit,
    const FPGAManagedControlRouterOptions &options,
    llvm::ArrayRef<ControlMMIORegion> regions,
    circt::firrtl::FModuleOp &router, std::string &error);
}
