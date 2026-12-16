// See LICENSE for license details.
#ifndef GOLDENGATE_EXTERNALMODULEDEPENDENCIES_H
#define GOLDENGATE_EXTERNALMODULEDEPENDENCIES_H
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include "mlir/IR/Builders.h"
#include "llvm/ADT/StringSet.h"
#include <optional>
#include <string>

namespace goldengate {
inline constexpr llvm::StringLiteral externalDependencyAttribute =
    "goldengate.externalDependencies";

inline std::optional<uint64_t> externalDependencyWidth(mlir::Type type) {
  using namespace circt::firrtl;
  if (mlir::isa<ClockType, ResetType, AsyncResetType>(type)) return 1;
  if (auto integer = mlir::dyn_cast<FIRRTLBaseType>(type)) {
    if (!mlir::isa<UIntType, SIntType>(integer)) return std::nullopt;
    auto width = integer.getBitWidthOrSentinel();
    if (width > 0) return width;
  }
  return std::nullopt;
}

inline mlir::DictionaryAttr externalDependencySignature(
    circt::firrtl::FExtModuleOp module) {
  mlir::Builder b(module.getContext());
  llvm::SmallVector<mlir::Attribute> ports;
  for (auto port : module.getPorts())
    ports.push_back(b.getDictionaryAttr({
        b.getNamedAttr("name", port.name),
        b.getNamedAttr("type", mlir::TypeAttr::get(port.type)),
        b.getNamedAttr("input", b.getBoolAttr(port.direction == circt::firrtl::Direction::In))}));
  return b.getDictionaryAttr({
      b.getNamedAttr("defname", b.getStringAttr(module.getDefname().value_or(module.getName()))),
      b.getNamedAttr("parameters", module.getParameters()),
      b.getNamedAttr("ports", b.getArrayAttr(ports))});
}

inline std::optional<uint64_t> externalDependencyInteger(mlir::Attribute attr) {
  auto value = mlir::dyn_cast_or_null<mlir::IntegerAttr>(attr);
  if (!value || mlir::isa<mlir::BoolAttr>(attr) ||
      value.getValue().getBitWidth() > 64 || value.getValue().isNegative())
    return std::nullopt;
  return value.getValue().getZExtValue();
}

// Contracts describe combinational paths only. They do not authorize changing
// the external RTL, clock, reset, or physical state. Every output bit must have
// a non-overlapping range; an empty input list is an explicit no-path statement.
inline mlir::LogicalResult validateExternalDependencyContract(
    circt::firrtl::FExtModuleOp module, mlir::DictionaryAttr contract,
    std::string &error) {
  using namespace mlir;
  using namespace circt::firrtl;
  auto reject = [&](llvm::StringRef why) { error = why.str(); return failure(); };
  if (!contract || externalDependencyInteger(contract.get("schema")) != 1 || !module.getLayers().empty() ||
      contract.getAs<DictionaryAttr>("signature") != externalDependencySignature(module))
    return reject("external dependency contract signature differs");
  auto digest = contract.getAs<StringAttr>("sourceSHA256");
  auto paths = contract.getAs<ArrayAttr>("outputs");
  if (!digest || digest.getValue().size() != 64 || !paths)
    return reject("external dependency contract needs source digest and output paths");
  for (char c : digest.getValue())
    if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f'))
      return reject("external dependency source digest must be lowercase SHA256");
  llvm::StringSet<> seen;
  for (auto attr : paths) {
    auto row = dyn_cast<DictionaryAttr>(attr);
    auto name = row ? row.getAs<StringAttr>("port") : StringAttr();
    auto ranges = row ? row.getAs<ArrayAttr>("ranges") : ArrayAttr();
    std::optional<unsigned> index;
    if (name) for (auto [i, port] : llvm::enumerate(module.getPorts()))
      if (port.name == name) index = i;
    if (!index || module.getPortDirection(*index) != Direction::Out ||
        !seen.insert(name.getValue()).second || !ranges)
      return reject("external dependency output identity differs");
    auto width = externalDependencyWidth(module.getPortType(*index));
    if (!width) return reject("external dependency output needs a flat known width");
    uint64_t next = 0;
    for (auto rawRange : ranges) {
      auto range = dyn_cast<DictionaryAttr>(rawRange);
      if (!range) return reject("external dependency range is not a dictionary");
      auto lo = externalDependencyInteger(range.get("lo"));
      auto length = externalDependencyInteger(range.get("width"));
      auto inputs = range.getAs<ArrayAttr>("inputs");
      if (!lo || !length || !*length || *lo != next || next > *width ||
          *length > *width - next || !inputs)
        return reject("external dependency ranges must cover every output bit exactly once");
      llvm::StringSet<> used;
      for (auto input : inputs) {
        auto name = dyn_cast<StringAttr>(input);
        std::optional<unsigned> selected;
        if (name) for (auto [i, port] : llvm::enumerate(module.getPorts()))
          if (port.name == name) selected = i;
        if (!selected || module.getPortDirection(*selected) != Direction::In ||
            !externalDependencyWidth(module.getPortType(*selected)) ||
            !used.insert(name.getValue()).second)
          return reject("external dependency input identity differs");
      }
      next += *length;
    }
    if (next != *width) return reject("external dependency output has uncovered bits");
  }
  for (auto port : module.getPorts())
    if (port.direction == Direction::Out && !seen.count(port.getName()))
      return reject("external dependency contract omits an output");
  return success();
}

// Read the input port indices for a ground output slice. The caller follows
// their actual instance drivers; no input is treated as a register by default.
inline mlir::LogicalResult externalDependencyInputs(
    circt::firrtl::FExtModuleOp module, unsigned output, uint64_t lo,
    uint64_t width, llvm::SmallVectorImpl<unsigned> &inputs, std::string &error) {
  using namespace mlir;
  auto contract = module->getAttrOfType<DictionaryAttr>(externalDependencyAttribute);
  if (failed(validateExternalDependencyContract(module, contract, error))) return failure();
  auto full = output < module.getNumPorts() ? externalDependencyWidth(module.getPortType(output)) : std::nullopt;
  if (!full || module.getPortDirection(output) != circt::firrtl::Direction::Out ||
      !width || lo > *full || width > *full - lo) {
    error = "external dependency selection exceeds its output"; return failure();
  }
  llvm::SmallVector<unsigned> selected;
  for (auto attr : contract.getAs<ArrayAttr>("outputs")) {
    auto row = cast<DictionaryAttr>(attr);
    if (row.getAs<StringAttr>("port").getValue() != module.getPortName(output)) continue;
    for (auto rawRange : row.getAs<ArrayAttr>("ranges")) {
      auto range = cast<DictionaryAttr>(rawRange);
      uint64_t begin = *externalDependencyInteger(range.get("lo"));
      uint64_t length = *externalDependencyInteger(range.get("width"));
      if (begin >= lo + width || begin + length <= lo) continue;
      for (auto name : range.getAs<ArrayAttr>("inputs"))
        for (auto [i, port] : llvm::enumerate(module.getPorts()))
          if (port.name == cast<StringAttr>(name) && !llvm::is_contained(selected, unsigned(i)))
            selected.push_back(i);
    }
  }
  inputs.assign(selected.begin(), selected.end());
  return success();
}

// Preflight every JSON record, parameter, port and retained path/inline source
// source before installing any contract. Existing contracts reject a repeat.
mlir::LogicalResult installExternalDependencyContracts(
    circt::firrtl::CircuitOp circuit, llvm::StringRef filename,
    std::string &error);
// Install only catalogue records whose source and complete signature match.
// Unknown sources or parameterizations retain unresolved-blackbox analysis.
mlir::LogicalResult installKnownExternalDependencyContracts(
    circt::firrtl::CircuitOp circuit, std::string &error);
} // namespace goldengate
#endif
