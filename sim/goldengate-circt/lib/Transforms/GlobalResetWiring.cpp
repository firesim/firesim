// See LICENSE for license details.
#include "goldengate/SignalWiring.h"

using namespace mlir;
using namespace circt::firrtl;


LogicalResult goldengate::wireGlobalReset(CircuitOp circuit, unsigned &wired,
                                          std::string &error) {
  return goldengate::detail::wireSignal(circuit, wired, error, false, false);
}

LogicalResult goldengate::wireHostClock(CircuitOp circuit, unsigned &wired,
                                       std::string &error, bool retainSource) {
  return goldengate::detail::wireSignal(circuit, wired, error, true, retainSource);
}
