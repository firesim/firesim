// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include "mlir/IR/Builders.h"
#include "llvm/Support/MathExtras.h"
#include <limits>
#include <algorithm>
#include <string>
namespace goldengate {
inline bool isFASEDCompleteConfig(mlir::DictionaryAttr key) {
  auto cls = key ? key.getAs<mlir::StringAttr>("class") : mlir::StringAttr();
  return cls && cls.getValue() == "firesim.lib.bridges.CompleteConfig";
}
inline unsigned getFASEDConfiguredCapacity(circt::firrtl::CircuitOp circuit) {
  auto raw = circuit->getAttr("goldengate.fasedBaseCapacity");
  if (!raw) return 16;
  auto value = mlir::dyn_cast<mlir::IntegerAttr>(raw);
  return value && !mlir::isa<mlir::BoolAttr>(value) &&
      value.getValue().getBitWidth() <= 64 &&
      (value.getInt() == 16 || value.getInt() == 32) ? value.getInt() : 0;
}
// BaseConfig's optional-edge defaults are derived from the selected BaseParams,
// before maxFlight caps the total capacity. This dictionary is a read-only
// view; never replace a retained constructor or its serialized optional fields.
// Classless historical fixtures keep their explicit-edge validation contract.
inline mlir::DictionaryAttr getFASEDEffectiveEdge(
    mlir::DictionaryAttr key, unsigned configuredCapacity = 16) {
  using namespace mlir;
  auto raw = key ? key.get("axi4Edge") : Attribute();
  auto edge = dyn_cast_or_null<DictionaryAttr>(raw);
  if (!isFASEDCompleteConfig(key)) return edge;
  bool absent = !raw || isa<UnitAttr>(raw);
  if (!absent && !edge) return {};
  Builder b(key.getContext());
  NamedAttrList fields;
  if (edge) fields.append(edge.getValue());
  if (absent) {
    auto widths = key.getAs<DictionaryAttr>("axi4Widths");
    auto bits = widths ? widths.getAs<IntegerAttr>("addrBits") : IntegerAttr();
    if (!bits || isa<BoolAttr>(bits) || bits.getValue().getBitWidth() > 64 ||
        bits.getInt() < 1 || bits.getInt() > 62) return {};
    fields.set("maxReadTransfer", b.getI64IntegerAttr(256));
    fields.set("maxWriteTransfer", b.getI64IntegerAttr(256));
    fields.set("address", b.getArrayAttr({b.getDictionaryAttr({
      b.getNamedAttr("base", b.getI64IntegerAttr(0)),
      b.getNamedAttr("mask", b.getI64IntegerAttr((uint64_t(1) << bits.getInt()) - 1))})}));
  }
  for (auto name : {"idReuse", "maxFlight"}) {
    auto value = fields.get(name);
    if (!value || isa<UnitAttr>(value))
      fields.set(name, b.getI64IntegerAttr(configuredCapacity));
  }
  return fields.getDictionary(key.getContext());
}
inline mlir::DictionaryAttr getFASEDEffectiveEdge(
    circt::firrtl::CircuitOp circuit, mlir::DictionaryAttr key) {
  return getFASEDEffectiveEdge(key, getFASEDConfiguredCapacity(circuit));
}
inline mlir::StringAttr getFASEDMemoryRegionName(
    mlir::DictionaryAttr key, unsigned constructorIndex) {
  using namespace mlir;
  auto raw = key ? key.get("memoryRegionName") : Attribute();
  if (auto name = dyn_cast_or_null<StringAttr>(raw)) return name;
  if (isFASEDCompleteConfig(key) && (!raw || isa<UnitAttr>(raw)))
    return StringAttr::get(key.getContext(),
        "FASEDMemoryTimingModel_" + std::to_string(constructorIndex));
  return {};
}
struct FASEDGeometry {
  unsigned dataBits = 64, readBeats = 8, writeBeats = 8;
  unsigned addrBits = 35;
  unsigned idReuse = 1;
  uint64_t maxFlight = 10;
  unsigned idBits = 4;
  unsigned byteBits() const { return llvm::Log2_64(dataBits / 8); }
  unsigned pendingBits(unsigned capacity) const {
    return llvm::Log2_64_Ceil(capacity + 1);
  }
  unsigned readDepth() const {
    return llvm::PowerOf2Ceil(uint64_t(readBeats) * idReuse);
  }
};
inline FASEDGeometry getFASEDGeometryFromConstructor(mlir::DictionaryAttr key,
                                                   unsigned configuredCapacity = 16) {
  using namespace mlir;
  FASEDGeometry result;
  auto get = [](DictionaryAttr d, llvm::StringRef n, unsigned fallback) {
    auto a = d ? d.getAs<IntegerAttr>(n) : IntegerAttr();
    if (!a)
      return d && d.get(n) ? 0u : fallback;
    if (isa<BoolAttr>(a) || a.getValue().getBitWidth() > 64 || a.getInt() <= 0 ||
        uint64_t(a.getInt()) > std::numeric_limits<unsigned>::max())
      return 0u;
    return unsigned(a.getInt());
  };
  auto widths =
      key ? key.getAs<DictionaryAttr>("axi4Widths") : DictionaryAttr();
  auto edge = getFASEDEffectiveEdge(key, configuredCapacity);
  if (isFASEDCompleteConfig(key) && !edge) {
    result.maxFlight = 0;
    return result;
  }
  result.dataBits = get(widths, "dataBits", widths ? 0 : 64);
  result.addrBits = get(widths, "addrBits", 35);
  result.idBits = get(widths, "idBits", 4);
  result.readBeats = get(edge, "maxReadTransfer", 8);
  result.writeBeats = get(edge, "maxWriteTransfer", 8);
  result.idReuse = get(edge, "idReuse", 1);
  if (auto flight = edge ? edge.getAs<mlir::IntegerAttr>("maxFlight")
                         : mlir::IntegerAttr())
    result.maxFlight =
        !isa<BoolAttr>(flight) && flight.getValue().getBitWidth() <= 64 && flight.getInt() > 0
            ? uint64_t(flight.getInt())
            : 0;
  else
    result.maxFlight = edge && edge.get("maxFlight") ? 0 : 10;
  return result;
}
inline FASEDGeometry getFASEDGeometry(circt::firrtl::CircuitOp circuit) {
  using namespace mlir;
  DictionaryAttr key;
  for (auto module : circuit.getOps<circt::firrtl::FModuleOp>())
    if (module.getName() == "GGFASEDTokenEngine")
      key =
          module->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor");
  if (!key)
    if (auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations"))
      for (auto a : raw)
        if (auto row = dyn_cast<DictionaryAttr>(a))
          if (auto widget = row.getAs<StringAttr>("widgetClass"))
            if (widget.getValue() == "midas.models.FASEDMemoryTimingModel")
              key = row.getAs<DictionaryAttr>("widgetConstructorKey");
  return getFASEDGeometryFromConstructor(key, getFASEDConfiguredCapacity(circuit));
}

inline bool validFASEDGeometry(const FASEDGeometry &g) {
  return g.idBits >= 1 && g.idBits <= 16 && g.addrBits >= 1 && g.addrBits <= 62 &&
         g.dataBits >= 8 && g.dataBits <= 1024 &&
         llvm::isPowerOf2_32(g.dataBits) && g.readBeats && g.readBeats <= 256 &&
         g.writeBeats && g.writeBeats <= 256 && g.idReuse &&
         g.idReuse <= 65536 && g.maxFlight;
}
inline unsigned getFASEDEffectiveCapacity(circt::firrtl::CircuitOp circuit,
                                         const FASEDGeometry &geometry) {
  auto base =
      circuit->getAttrOfType<mlir::IntegerAttr>("goldengate.fasedBaseCapacity");
  return std::min<uint64_t>(geometry.maxFlight,
                            unsigned(base ? base.getInt() : 16));
}
inline unsigned getFASEDEffectiveCapacity(circt::firrtl::CircuitOp circuit) {
  return getFASEDEffectiveCapacity(circuit, getFASEDGeometry(circuit));
}
inline bool needsFASEDReadTranslation(const FASEDGeometry &g,
                                      unsigned maxRequests) {
  uint64_t virtualState = uint64_t(g.idReuse) * (uint64_t(1) << g.idBits) * g.readBeats * g.dataBits;
  uint64_t physicalState = uint64_t(maxRequests) * g.readBeats * g.dataBits;
  return virtualState > 0x20000 && virtualState > physicalState + 0x10000;
}
} // namespace goldengate
