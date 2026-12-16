// See LICENSE for license details.
#include "goldengate/ExternalModuleDependencies.h"
#include "goldengate/KnownExternalModuleDependencies.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/Support/JSON.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/SHA256.h"
#include <map>
#include <set>
using namespace mlir;
using namespace circt::firrtl;

namespace {
using namespace goldengate;
// Paths may relocate when inputs are snapshotted. Bind a complete source set
// by unique basename and exact bytes, in a canonical order independent of the
// annotation order. NUL separates each name from its lowercase hexadecimal
// digest; LF terminates each entry. Neither separator is allowed in a name.
std::string sourceFileSetDigest(
    const std::map<std::string, std::string> &files) {
  llvm::SHA256 hash;
  for (const auto &[name, digest] : files) {
    hash.update(name);
    hash.update(llvm::StringRef("\0", 1));
    hash.update(digest);
    hash.update("\n");
  }
  return llvm::toHex(hash.final(), true);
}

LogicalResult install(CircuitOp circuit, llvm::StringRef contents,
                      std::string &error, bool knownOnly) {
  auto reject = [&](llvm::Twine why) { error = why.str(); return failure(); };
  auto parsed = llvm::json::parse(contents);
  if (!parsed)
    return reject("cannot parse external dependency contracts: " +
                  llvm::toString(parsed.takeError()));
  auto *root = parsed->getAsObject();
  if (!root || root->getInteger("schema") != 1)
    return reject("external dependency contracts require schema one");
  auto *records = root->getArray("modules");
  if (!records || records->empty()) return reject("external dependency contracts require module records");
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!raw) {
    if (knownOnly) return success();
    return reject("external dependency contracts need retained source annotations");
  }
  Builder b(circuit.getContext());
  SmallVector<std::pair<FExtModuleOp, DictionaryAttr>> staged;
  std::set<Operation *> matched;
  for (auto &value : *records) {
    auto *record = value.getAsObject();
    auto name = record ? record->getString("defname") : std::nullopt;
    auto digest = record ? record->getString("source_sha256") : std::nullopt;
    auto *ports = record ? record->getArray("ports") : nullptr;
    auto *parameters = record ? record->getArray("parameters") : nullptr;
    auto *outputs = record ? record->getArray("outputs") : nullptr;
    if (!name || name->empty() || !digest || !ports || !parameters || !outputs)
      return reject("external dependency record omits its source/signature/paths");
    std::map<std::string, std::string> expectedFiles;
    bool hasFileSet = record->get("source_files") != nullptr;
    if (hasFileSet) {
      auto *files = record->getArray("source_files");
      if (!files || files->empty())
        return reject("external dependency source_files must be a nonempty array");
      for (auto &entry : *files) {
        auto *file = entry.getAsObject();
        auto fileName = file ? file->getString("name") : std::nullopt;
        auto fileDigest = file ? file->getString("sha256") : std::nullopt;
        if (!fileName || fileName->empty() || *fileName == "." ||
            *fileName == ".." || fileName->contains('/') ||
            fileName->contains('\\') || fileName->contains('\0') ||
            fileName->contains('\n') || fileName->contains('\r') ||
            !fileDigest || fileDigest->size() != 64 ||
            !llvm::all_of(*fileDigest, [](char c) {
              return llvm::StringRef("0123456789abcdef").contains(c);
            }) ||
            !expectedFiles.emplace(fileName->str(), fileDigest->str()).second)
          return reject("external dependency source_files has invalid or duplicate entries");
      }
      if (sourceFileSetDigest(expectedFiles) != *digest)
        return reject("external dependency source_files aggregate SHA256 differs");
    }
    std::map<std::string, std::pair<std::string, std::string>> expectedParameters;
    for (auto &entry : *parameters) {
      auto *parameter = entry.getAsObject();
      auto key = parameter ? parameter->getString("name") : std::nullopt;
      auto initial = parameter ? parameter->getString("value") : std::nullopt;
      auto type = parameter ? parameter->getString("firrtl_type") : std::nullopt;
      if (!key || key->empty() || !initial || initial->empty() || !type ||
          type->empty() ||
          !expectedParameters.emplace(key->str(),
              std::make_pair(initial->str(), type->str())).second)
        return reject("external dependency parameter signature is malformed");
    }
    SmallVector<Attribute> paths;
    for (auto &entry : *outputs) {
      auto *output = entry.getAsObject();
      auto port = output ? output->getString("port") : std::nullopt;
      auto *ranges = output ? output->getArray("ranges") : nullptr;
      if (!port || !ranges) return reject("external dependency output paths are malformed");
      SmallVector<Attribute> rows;
      for (auto &part : *ranges) {
        auto *range = part.getAsObject();
        auto lo = range ? range->getInteger("lo") : std::nullopt;
        auto width = range ? range->getInteger("width") : std::nullopt;
        auto *inputs = range ? range->getArray("inputs") : nullptr;
        if (!lo || !width || !inputs || *lo < 0 || *width <= 0)
          return reject("external dependency bit range is malformed");
        SmallVector<Attribute> fields;
        for (auto &input : *inputs) {
          auto field = input.getAsString();
          if (!field) return reject("external dependency input must be a port name");
          fields.push_back(b.getStringAttr(*field));
        }
        rows.push_back(b.getDictionaryAttr({
            b.getNamedAttr("lo", b.getI64IntegerAttr(*lo)),
            b.getNamedAttr("width", b.getI64IntegerAttr(*width)),
            b.getNamedAttr("inputs", b.getArrayAttr(fields))}));
      }
      paths.push_back(b.getDictionaryAttr({
          b.getNamedAttr("port", b.getStringAttr(*port)),
          b.getNamedAttr("ranges", b.getArrayAttr(rows))}));
    }
    bool found = false;
    for (auto external : circuit.getOps<FExtModuleOp>()) {
      if (external.getDefname().value_or(external.getName()) != *name || external.getNumPorts() != ports->size() ||
          external.getParameters().size() != expectedParameters.size()) continue;
      bool signatureMatches = true;
      for (auto [i, port] : llvm::enumerate(external.getPorts())) {
        auto *expected = (*ports)[i].getAsObject();
        auto portName = expected ? expected->getString("name") : std::nullopt;
        auto direction = expected ? expected->getString("direction") : std::nullopt;
        auto type = expected ? expected->getString("type") : std::nullopt;
        auto width = expected ? expected->getInteger("width") : std::nullopt;
        llvm::StringRef typeName;
        if (isa<UIntType>(port.type)) typeName = "UInt";
        else if (isa<SIntType>(port.type)) typeName = "SInt";
        else if (isa<ClockType>(port.type)) typeName = "Clock";
        else if (isa<AsyncResetType>(port.type)) typeName = "AsyncReset";
        else if (isa<ResetType>(port.type)) typeName = "Reset";
        auto actualWidth = externalDependencyWidth(port.type);
        signatureMatches &= portName && *portName == port.getName() && direction &&
            *direction == (port.direction == Direction::In ? "input" : "output") &&
            type && !typeName.empty() && *type == typeName && width && *width > 0 &&
            actualWidth && *actualWidth == uint64_t(*width);
      }
      for (auto attr : external.getParameters()) {
        auto parameter = dyn_cast<ParamDeclAttr>(attr);
        auto integer = parameter ? dyn_cast_or_null<IntegerAttr>(parameter.getValue()) : IntegerAttr();
        if (!integer) { signatureMatches = false; break; }
        llvm::SmallString<32> number;
        integer.getValue().toString(number, 10, integer.getType().isSignedInteger());
        std::string type;
        llvm::raw_string_ostream typeStream(type);
        integer.getType().print(typeStream);
        auto expected = expectedParameters.find(parameter.getName().str());
        signatureMatches &= expected != expectedParameters.end() &&
            expected->second.first == number.str() &&
            expected->second.second == typeStream.str();
      }
      if (!signatureMatches) continue;
      std::set<std::string> sources;
      std::set<std::pair<std::string, std::string>> inlineSources;
      for (auto attr : raw) if (auto annotation = dyn_cast<DictionaryAttr>(attr)) {
        auto cls = annotation.getAs<StringAttr>("class");
        auto target = annotation.getAs<StringAttr>("target");
        if (!cls || !target) continue;
        auto targetName = target.getValue();
        if (targetName == (circuit.getName() + "." + external.getName()).str() ||
            targetName == ("~" + circuit.getName() + "|" + external.getName()).str()) {
          if (cls.getValue() == "firrtl.transforms.BlackBoxPathAnno") {
            if (auto path = annotation.getAs<StringAttr>("path"))
              sources.insert(path.getValue().str());
          } else if (cls.getValue() == "firrtl.transforms.BlackBoxInlineAnno") {
            auto name = annotation.getAs<StringAttr>("name");
            auto text = annotation.getAs<StringAttr>("text");
            if (!name || name.getValue().empty() || !text)
              return reject("external dependency inline source lacks name/text");
            inlineSources.emplace(name.getValue().str(), text.getValue().str());
          }
        }
      }
      if (!hasFileSet && sources.size() + inlineSources.size() != 1) {
        if (knownOnly) continue;
        return reject("external dependency contract needs one retained source");
      }
      std::string actualDigest;
      if (hasFileSet) {
        std::map<std::string, std::string> actualFiles;
        bool invalidSource = false;
        auto addSource = [&](llvm::StringRef path, llvm::StringRef contents) {
          llvm::SHA256 hash;
          hash.update(contents);
          auto name = llvm::sys::path::filename(path).str();
          if (!actualFiles.emplace(name, llvm::toHex(hash.final(), true)).second)
            invalidSource = true;
        };
        for (const auto &path : sources) {
          auto source = llvm::MemoryBuffer::getFile(path);
          if (!source) { invalidSource = true; break; }
          addSource(path, (*source)->getBuffer());
        }
        for (const auto &[name, text] : inlineSources)
          addSource(name, text);
        if (invalidSource || actualFiles != expectedFiles) {
          if (knownOnly) continue;
          return reject("external dependency complete source file set differs");
        }
        actualDigest = sourceFileSetDigest(actualFiles);
      } else {
        llvm::SHA256 hash;
        if (!sources.empty()) {
          auto source = llvm::MemoryBuffer::getFile(*sources.begin());
          if (!source) {
            if (knownOnly) continue;
            return reject("external dependency source file cannot be read");
          }
          hash.update((*source)->getBuffer());
        } else {
          hash.update(inlineSources.begin()->second);
        }
        actualDigest = llvm::toHex(hash.final(), true);
      }
      if (actualDigest != *digest) {
        if (knownOnly) continue;
        return reject("external dependency contract source SHA256 differs");
      }
      found = true;
      if (!matched.insert(external.getOperation()).second)
        return reject("external dependency contract is repeated");
      auto contract = b.getDictionaryAttr({
          b.getNamedAttr("schema", b.getI64IntegerAttr(1)),
          b.getNamedAttr("signature", externalDependencySignature(external)),
          b.getNamedAttr("sourceSHA256", b.getStringAttr(*digest)),
          b.getNamedAttr("outputs", b.getArrayAttr(paths))});
      if (failed(validateExternalDependencyContract(external, contract, error))) return failure();
      if (auto existing = external->getAttr(externalDependencyAttribute)) {
        // Baseline compilation revisits the catalogue after ground lowering.
        // An exact already-installed contract is idempotent only in this path.
        if (!knownOnly || existing != contract)
          return reject("external dependency contract is repeated");
        continue;
      }
      staged.emplace_back(external, contract);
    }
    if (!found && !knownOnly) return reject("external dependency record matches no definition with the same ports/parameters");
  }
  // Every rejection occurs above. Publishing contracts changes metadata only;
  // instances, physical state, blackbox source and clock/reset paths remain.
  for (auto [external, contract] : staged)
    external->setAttr(externalDependencyAttribute, contract);
  return success();
}
} // namespace

LogicalResult goldengate::installExternalDependencyContracts(
    CircuitOp circuit, llvm::StringRef filename, std::string &error) {
  auto file = llvm::MemoryBuffer::getFile(filename);
  if (!file) {
    error = "cannot read external dependency contracts";
    return failure();
  }
  return install(circuit, (*file)->getBuffer(), error, false);
}

LogicalResult goldengate::installKnownExternalDependencyContracts(
    CircuitOp circuit, std::string &error) {
  bool selected = llvm::any_of(circuit.getOps<FExtModuleOp>(), [](auto external) {
    auto name = external.getDefname().value_or(external.getName());
    return name == "CVA6CoreBlackbox" || name == "RoccBlackBox" ||
           name == "HLSGCDAccelBlackBox" || name == "AraBlackbox";
  });
  if (!selected) return success();
  return install(circuit, detail::externalModuleDependencyCatalog, error, true);
}
