// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>

namespace goldengate {
// CPUManagedAXI4Key supplies the transaction-ID width independently of host
// DRAM IDs. The existing U250/F2 path defaults to 16; V80 uses 6.
inline mlir::LogicalResult getCPUManagedIDBits(
    circt::firrtl::CircuitOp circuit, unsigned &bits, std::string &error) {
  auto raw = circuit->getAttr("goldengate.cpuManagedIDBits");
  auto value = mlir::dyn_cast_or_null<mlir::IntegerAttr>(raw);
  if (raw && (!value || value.getValue().getBitWidth() > 64 ||
              value.getInt() < 1 || value.getInt() > 32)) {
    error = "CPU-managed AXI requires an integer ID width from 1 through 32";
    return mlir::failure();
  }
  bits = value ? unsigned(value.getInt()) : 16;
  return mlir::success();
}

// Stream words remain 512 bits. CPUManagedStreamEngine permits a narrower
// power-of-two AXI beat and retains independent adapter state for each stream.
// Its advertised 4 KiB transfer must fit AXI's maximum 256 beats.
inline mlir::LogicalResult getCPUManagedDataBits(
    circt::firrtl::CircuitOp circuit, unsigned &bits, std::string &error) {
  auto raw = circuit->getAttr("goldengate.cpuManagedDataBits");
  auto value = mlir::dyn_cast_or_null<mlir::IntegerAttr>(raw);
  if (raw && (!value || value.getValue().getBitWidth() > 64 ||
              value.getInt() < 128 || value.getInt() > 512 ||
              (value.getInt() & (value.getInt() - 1)))) {
    error = "CPU-managed AXI requires a power-of-two data width from 128 through 512";
    return mlir::failure();
  }
  bits = value ? unsigned(value.getInt()) : 512;
  return mlir::success();
}

inline mlir::LogicalResult getPlatformHasQSFP(
    circt::firrtl::CircuitOp circuit, bool isF2, bool &enabled,
    std::string &error) {
  auto raw = circuit->getAttr("goldengate.platformHasQSFP");
  auto value = mlir::dyn_cast_or_null<mlir::BoolAttr>(raw);
  if (raw && !value) {
    error = "physical QSFP selection requires a boolean platform flag";
    return mlir::failure();
  }
  enabled = value ? value.getValue() : !isF2;
  return mlir::success();
}
} // namespace goldengate
