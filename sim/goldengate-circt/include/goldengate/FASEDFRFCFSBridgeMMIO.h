// See LICENSE for license details.
#ifndef GOLDENGATE_FASED_FRFCFS_BRIDGE_MMIO_H
#define GOLDENGATE_FASED_FRFCFS_BRIDGE_MMIO_H
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate {
// Attach every independently materialized DDR bank to its selected model.
// Preserve the selected FIFO/first-ready and optional-LLC register schema.
// Close model programming/statistics and ingress-relaxed
// ports; observe the existing functional host responses without intercepting
// their ready/valid path. Host reset controls bank state; target reset/fire
// continue to control the timing model only. Expose fasedBridge_mcr[_index] for the
// common MCRFile transport. Retain diagnostic model outputs and other ports.
// Requires unique uninstantiated top/bank and exact typed boundaries. All
// model validation precedes mutation; late rejection preserves IR/annotations.
// The bank argument must be the original model-zero bank. Later banks are
// selected by constructor order and validated against retained identities.
mlir::LogicalResult attachFASEDFRFCFSMMIO(circt::firrtl::CircuitOp circuit,
                                          circt::firrtl::FModuleOp bank,
                                          std::string &error);
} // namespace goldengate
#endif
