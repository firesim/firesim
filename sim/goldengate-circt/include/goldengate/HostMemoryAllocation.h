// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include "goldengate/FASEDGeometry.h"
#include "llvm/Support/ConvertUTF.h"
#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <vector>
namespace goldengate {
struct HostMemoryRegionAllocation {
  mlir::StringAttr name;
  uint64_t virtualBase = 0, virtualBound = 0, requestedBytes = 0;
  uint64_t allocatedBytes = 0, hostBase = 0;
  llvm::SmallVector<unsigned> constructors;
  int64_t offset() const { return int64_t(hostBase) - int64_t(virtualBase); }
};
struct HostMemoryAllocation {
  llvm::SmallVector<mlir::DictionaryAttr> constructors;
  llvm::SmallVector<HostMemoryRegionAllocation> regions;
  llvm::SmallVector<unsigned> constructorRegions;
  uint64_t totalBytes = 0;
};
// FPGATop.scala groups all bridges with the same name, takes their combined
// virtual span (including holes), sorts by unrounded size/name descending,
// then page-rounds each allocation. The result and IR remain unchanged on error.
inline mlir::LogicalResult getHostMemoryAllocation(
    circt::firrtl::CircuitOp circuit, unsigned hostBits,
    HostMemoryAllocation &result, std::string &error) {
  using namespace mlir;
  auto reject = [&](llvm::StringRef why) { error = why.str(); return failure(); };
  if (!hostBits || hostBits > 62)
    return reject("LoadMem allocation requires a bounded host address width");
  HostMemoryAllocation plan;
  if (auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations"))
    for (auto attr : raw) if (auto row = dyn_cast<DictionaryAttr>(attr))
      if (auto widget = row.getAs<StringAttr>("widgetClass");
          widget && widget.getValue() == "midas.models.FASEDMemoryTimingModel") {
        auto key = row.getAs<DictionaryAttr>("widgetConstructorKey");
        if (!key) return reject("LoadMem FASED allocation lacks constructor metadata");
        plan.constructors.push_back(key);
      }
  // Historical standalone fixtures retain the constructor only on the engine.
  if (plan.constructors.empty())
    for (auto m : circuit.getOps<circt::firrtl::FModuleOp>())
      if (m.getName() == "GGFASEDTokenEngine")
        if (auto key = m->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor"))
          plan.constructors.push_back(key);
  std::map<std::string, unsigned> byName;
  auto integer = [](Attribute attr) -> IntegerAttr {
    auto value = dyn_cast_or_null<IntegerAttr>(attr);
    return value && !isa<BoolAttr>(attr) && value.getValue().getBitWidth() <= 64 ? value : IntegerAttr();
  };
  for (auto [index, key] : llvm::enumerate(plan.constructors)) {
    auto name = getFASEDMemoryRegionName(key, index);
    auto widths = key.getAs<DictionaryAttr>("axi4Widths");
    auto width = integer(widths ? widths.get("addrBits") : Attribute());
    auto edge = getFASEDEffectiveEdge(circuit, key);
    auto addresses = edge ? edge.getAs<ArrayAttr>("address") : ArrayAttr();
    if (!name || name.getValue().empty() || !width || width.getInt() < 1 ||
        width.getInt() > 62 || !addresses || addresses.empty())
      return reject("LoadMem requires bounded, named memory allocations");
    llvm::SmallVector<llvm::UTF16> sortName;
    if (!llvm::convertUTF8ToUTF16String(name.getValue(), sortName))
      return reject("LoadMem region names must be valid UTF-8");
    uint64_t base = UINT64_MAX, bound = 0;
    uint64_t limit = (uint64_t(1) << width.getInt()) - 1;
    for (auto attr : addresses) {
      auto set = dyn_cast<DictionaryAttr>(attr);
      auto x = integer(set ? set.get("base") : Attribute());
      auto y = integer(set ? set.get("mask") : Attribute());
      if (!x || !y || x.getInt() < 0 || y.getInt() < 0 ||
          (uint64_t(x.getInt()) & uint64_t(y.getInt())) ||
          (uint64_t(x.getInt()) | uint64_t(y.getInt())) > limit)
        return reject("LoadMem requires aligned nonnegative AddressSets within the guest address width");
      base = std::min(base, uint64_t(x.getInt()));
      bound = std::max(bound, uint64_t(x.getInt()) | uint64_t(y.getInt()));
    }
    auto [found, inserted] = byName.emplace(name.getValue().str(), plan.regions.size());
    if (inserted) {
      HostMemoryRegionAllocation region;
      region.name = name; region.virtualBase = base; region.virtualBound = bound;
      plan.regions.push_back(region);
    }
    auto &region = plan.regions[found->second];
    region.virtualBase = std::min(region.virtualBase, base);
    region.virtualBound = std::max(region.virtualBound, bound);
    region.constructors.push_back(index);
  }
  for (auto &region : plan.regions) {
    region.requestedBytes = region.virtualBound - region.virtualBase + 1;
    region.allocatedBytes = ((region.requestedBytes + 4095) >> 12) << 12;
  }
  auto utf16Name = [](StringAttr name) {
    llvm::SmallVector<llvm::UTF16> units;
    bool valid = llvm::convertUTF8ToUTF16String(name.getValue(), units);
    assert(valid); (void)valid;
    return units;
  };
  std::sort(plan.regions.begin(), plan.regions.end(), [&](const auto &a, const auto &b) {
    if (a.requestedBytes != b.requestedBytes) return a.requestedBytes > b.requestedBytes;
    auto x = utf16Name(a.name), y = utf16Name(b.name);
    // Scala String ordering compares UTF-16 code units, rather than UTF-8 bytes.
    return std::lexicographical_compare(y.begin(), y.end(), x.begin(), x.end());
  });
  const uint64_t capacity = uint64_t(1) << hostBits;
  plan.constructorRegions.resize(plan.constructors.size());
  for (auto [index, region] : llvm::enumerate(plan.regions)) {
    if (region.allocatedBytes > capacity - plan.totalBytes)
      return reject("LoadMem allocation exceeds physical host memory capacity");
    region.hostBase = plan.totalBytes;
    plan.totalBytes += region.allocatedBytes;
    for (auto constructor : region.constructors) plan.constructorRegions[constructor] = index;
  }
  result = std::move(plan);
  return success();
}
} // namespace goldengate
