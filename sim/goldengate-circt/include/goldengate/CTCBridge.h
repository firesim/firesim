// See LICENSE for license details.
#pragma once

#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>

namespace goldengate {
// Connect CTC HostPort channels to independent incoming and outgoing CPU
// queues. Unrelated targets keep their existing boundary.
mlir::LogicalResult attachCTCBridge(circt::firrtl::CircuitOp circuit,
                                  std::string &error);
mlir::LogicalResult mapCTCBridgeControl(circt::firrtl::CircuitOp circuit,
                                      unsigned addressBits, unsigned idBits,
                                      std::string &error);
}
