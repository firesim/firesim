// See LICENSE for license details.
#ifndef GOLDENGATE_FASED_DRAM_PROFILE_H
#define GOLDENGATE_FASED_DRAM_PROFILE_H
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <cstdint>
#include <string>
namespace goldengate {
// DramOrganizationParams.rowBits = log2Ceil(dramSize) - lineBits. These
// named profiles use four ranks, eight banks and the source default lineBits=8.
// Physical board capacity and constructor-sized guest addresses are separate.
struct FASEDDRAMGeometry {
  unsigned sizeBits = 34;
  unsigned rowBits() const { return sizeBits - 8; }
  uint32_t defaultRowMask() const { return (uint32_t(1) << (sizeBits - 18)) - 1; }
};
inline mlir::LogicalResult getFASEDDRAMGeometry(
    circt::firrtl::CircuitOp circuit, FASEDDRAMGeometry &result,
    std::string &error) {
  auto raw = circuit->getAttr("goldengate.fasedDRAMSizeBits");
  auto value = mlir::dyn_cast_or_null<mlir::IntegerAttr>(raw);
  if (raw && (!value || value.getValue().getBitWidth() > 64 ||
              (value.getInt() != 33 && value.getInt() != 34 && value.getInt() != 36))) {
    error = "FASED DDR organization requires integer size bits 33, 34 or 36";
    return mlir::failure();
  }
  result.sizeBits = value ? unsigned(value.getInt()) : 34;
  return mlir::success();
}
// A latency pipe may have base32 as well. Legacy DDR component callers still
// select their profile by capacity when this explicit model tag is absent.
inline mlir::LogicalResult getExplicitFASEDLatencyPipe(
    circt::firrtl::CircuitOp circuit, bool &selected, std::string &error) {
  auto raw = circuit->getAttr("goldengate.fasedMemoryModel");
  selected = false;
  if (!raw) return mlir::success();
  auto model = mlir::dyn_cast<mlir::StringAttr>(raw);
  if (!model || (model.getValue() != "latency-pipe" &&
                 model.getValue() != "latency-pipe-llc") ||
      circuit->hasAttr("goldengate.fasedDRAMProfile")) {
    error = "FASED explicit latency-pipe model must be a string selection without a DDR profile";
    return mlir::failure();
  }
  selected = true;
  return mlir::success();
}
inline bool isFASEDLatencyPipeLLC(circt::firrtl::CircuitOp circuit) {
  auto model = circuit->getAttrOfType<mlir::StringAttr>("goldengate.fasedMemoryModel");
  return model && model.getValue() == "latency-pipe-llc";
}
// Absent selection preserves the original FRFCFS/LLC component API. Production
// sets this separately from capacity: FCFS and LatencyPipe both have base16.
inline bool isFASEDFCFS(circt::firrtl::CircuitOp circuit) {
  auto profile =
      circuit->getAttrOfType<mlir::StringAttr>("goldengate.fasedDRAMProfile");
  return profile && (profile.getValue() == "fcfs" || profile.getValue() == "fcfs-llc");
}
inline bool hasFASEDLLC(circt::firrtl::CircuitOp circuit) {
  auto profile =
      circuit->getAttrOfType<mlir::StringAttr>("goldengate.fasedDRAMProfile");
  return !profile || profile.getValue() == "frfcfs-llc" || profile.getValue() == "fcfs-llc";
}
// The two declared banked LLC4MB profiles use two independent2048-set
// banks; the existing LLC4MB profiles keep one4096-set bank. The standalone
// banked materializer accepts broader constructor geometries separately.
struct FASEDLLCConfiguration {
  unsigned banks = 1;
  unsigned sets = 4096;
};
inline mlir::LogicalResult getFASEDLLCConfiguration(
    circt::firrtl::CircuitOp circuit, FASEDLLCConfiguration &result,
    std::string &error) {
  auto raw=circuit->getAttr("goldengate.fasedLLCBanks");
  auto value=mlir::dyn_cast_or_null<mlir::IntegerAttr>(raw);
  if(raw&&(!value||mlir::isa<mlir::BoolAttr>(raw)||value.getValue().getBitWidth()>64||
      (value.getInt()!=1&&value.getInt()!=2))) {
    error="selected LLC profiles require an integer bank count of one or two";return mlir::failure();
  }
  unsigned banks=value?unsigned(value.getInt()):1;
  if(banks>1&&!hasFASEDLLC(circuit)) {
    error="banked LLC selection requires an LLC timing profile";return mlir::failure();
  }
  result={banks,4096/banks};return mlir::success();
}
inline unsigned getFASEDDRAMBaseCapacity(circt::firrtl::CircuitOp circuit) {
  return isFASEDFCFS(circuit) ? 16 : 32;
}
} // namespace goldengate
#endif
