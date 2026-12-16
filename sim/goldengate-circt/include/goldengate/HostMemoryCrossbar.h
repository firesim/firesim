// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
#include <optional>
#include <vector>
namespace goldengate {
// Target ports appear in FPGATop connection order: sorted regions, then each
// region's original bridge order. LoadMem is always the first input.
struct HostMemoryCrossbarTarget {
  unsigned idBits = 4;
  unsigned maxFlightPerID = 2;
};
// FPGATop HostMemIdSpaceKey / AXI4IdSpaceConstraint. Indexed IDs may use
// zero bits (one FIFO domain); physical AXI ports still have at least one.
struct HostMemoryIDSpaceConstraint {
  unsigned idBits = 4;
  unsigned maxFlight = 8;
};
struct HostMemoryCrossbarOptions {
  unsigned channels = 2;
  unsigned channelAddressBits = 31;
  unsigned channelIDBits = 6;
  unsigned fasedMaxFlightPerID = 2;
  // Empty preserves the historical one-target API and exact generated hardware.
  std::vector<HostMemoryCrossbarTarget> targets;
  std::optional<HostMemoryIDSpaceConstraint> idSpace;
};
inline mlir::LogicalResult getHostMemoryIDSpaceConstraint(
    circt::firrtl::CircuitOp circuit,
    std::optional<HostMemoryIDSpaceConstraint> &result, std::string &error) {
  auto raw=circuit->getAttr("goldengate.hostMemoryIDReuse");
  if(!raw) {result.reset();return mlir::success();}
  auto dict=mlir::dyn_cast<mlir::DictionaryAttr>(raw);
  auto bits=dict?dict.getAs<mlir::IntegerAttr>("idBits"):mlir::IntegerAttr();
  auto flight=dict?dict.getAs<mlir::IntegerAttr>("maxFlight"):mlir::IntegerAttr();
  if(!dict||dict.size()!=2||!bits||!flight||
      mlir::isa<mlir::BoolAttr>(bits)||mlir::isa<mlir::BoolAttr>(flight)||
      bits.getValue().getBitWidth()>64||flight.getValue().getBitWidth()>64||
      bits.getInt()<0||bits.getInt()>16||flight.getInt()<1||flight.getInt()>2147483647) {
    error="host ID reuse requires integer idBits zero through16 and a positive signed32-bit maxFlight";
    return mlir::failure();
  }
  result=HostMemoryIDSpaceConstraint{unsigned(bits.getInt()),unsigned(flight.getInt())};
  return mlir::success();
}
// Materialize the AXI4Xbar and one through four default per-channel
// AXI4Buffers, including a non-power-of-two connected span.
// The LoadMem input has one ID bit (only ID0 is allocated), target has four;
// the default physical channel IDs include the disjoint LoadMem ID16. Explicit
// targets retain their complete ID spaces and original assignRanges mapping.
// No existing module
// or annotation is modified. Production attachment is a separate operation.
mlir::LogicalResult buildHostMemoryCrossbar(
    circt::firrtl::CircuitOp circuit, const HostMemoryCrossbarOptions &options,
    std::string &error);
// Attach the buffered translated FASED and scalar LoadMem masters directly to
// the crossbar, retaining all existing modules and consuming only their public
// memory pins. Host address width and constructor ID reuse must match options.
// Exposes mem_0[/mem_1] on GGHostMemoryCrossbarWrapper. This is a host-memory
// boundary; the platform shell still has to expose any unused physical ports.
mlir::LogicalResult attachHostMemoryCrossbar(
    circt::firrtl::CircuitOp circuit, const HostMemoryCrossbarOptions &options,
    std::string &error);
// Attach all constructor-ordered FASED ports in the original FPGATop region
// connection order, retaining independent full-ID masters and all source state.
// Physical channel geometry is taken from the circuit's negotiated platform.
mlir::LogicalResult attachFASEDHostMemoryCrossbar(
    circt::firrtl::CircuitOp circuit, std::string &error);
// Read-only validation of the complete active multi-source boundary. Regenerate
// the attachment and all crossbar helpers over its unchanged real predecessor,
// then compare complete definitions, including queue/arbitration logic.
mlir::LogicalResult validateFASEDHostMemoryCrossbar(
    circt::firrtl::CircuitOp circuit, std::string &error);
} // namespace goldengate
