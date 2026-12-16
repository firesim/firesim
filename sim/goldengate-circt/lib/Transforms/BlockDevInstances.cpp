// See LICENSE for license details.
#include "goldengate/BlockDevInstances.h"
#include "goldengate/RetainedAnnotationLiterals.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/SymbolTable.h"
#include <functional>
#include <map>
#include <set>

using namespace mlir;
using namespace circt::firrtl;

LogicalResult goldengate::isolateBlockDevInstance(CircuitOp circuit,
    unsigned index, unsigned count, std::string &error) {
  auto reject = [&](StringRef reason) { error = reason.str(); return failure(); };
  if (index >= count || circuit.getName() != "GGBlockDevResponseSchedulerWrapper")
    return reject("BlockDev isolation requires a completed device boundary");
  if (index + 1 == count) return success();

  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  OpBuilder b(circuit.getContext());
  std::map<std::string, std::string> modules, ports;
  FModuleOp top;
  SmallVector<FModuleOp> owners;
  std::set<std::string> names;
  for (auto module : circuit.getOps<FModuleLike>()) {
    auto name = module.getModuleName();
    names.insert(name.str());
    if (!name.starts_with("GGBlockDev") || name.starts_with("GGBlockDevMMIOBank") ||
        name.contains("_device"))
      continue;
    auto owner = dyn_cast<FModuleOp>(module.getOperation());
    if (!owner) return reject("BlockDev stage symbol is not an internal module");
    if (name == circuit.getName()) top = owner;
    owners.push_back(owner);
    modules.emplace(name.str(), blockDevStageName(name, index, count));
  }
  if (!raw || !top) return reject("BlockDev isolation needs retained annotations and an active top");
  for (auto &[oldName, newName] : modules)
    if (names.count(newName)) return reject("BlockDev stage namespace already exists");
  bool instantiated = false;
  circuit.walk([&](InstanceOp instance) { instantiated |= instance.getModuleName() == top.getName(); });
  if (instantiated) return reject("BlockDev completed top already has an instance");
  std::set<std::string> portNames;
  for (auto p : top.getPorts()) portNames.insert(p.name.str());
  SmallVector<Attribute> updatedPortNames;
  for (auto p : top.getPorts()) {
    auto name = p.name.getValue();
    if (!name.starts_with("blockdev_") || name.contains("_device")) {
      updatedPortNames.push_back(p.name);
      continue;
    }
    auto renamed = blockDevStageName(name, index, count);
    if (portNames.count(renamed)) return reject("BlockDev diagnostic port namespace already exists");
    ports.emplace(name.str(), renamed);
    updatedPortNames.push_back(b.getStringAttr(renamed));
  }

  auto oldRoot = circuit.getName().str(), nextRoot = modules.at(oldRoot);
  std::function<Attribute(Attribute)> retarget = [&](Attribute attr) -> Attribute {
    if (auto text = dyn_cast<StringAttr>(attr)) {
      auto target = text.getValue();
      if (!target.consume_front("~")) return attr;
      auto [root, local] = target.split('|');
      std::string rewritten = "~" + (root == oldRoot ? nextRoot : root.str());
      if (local.empty()) return b.getStringAttr(rewritten);
      auto [path, reference] = local.split('>');
      auto [owner, instances] = path.split('/');
      auto symbol = [&](StringRef name) -> std::string {
        auto found = modules.find(name.str());
        return found == modules.end() ? name.str() : found->second;
      };
      rewritten += "|" + symbol(owner);
      while (!instances.empty()) {
        auto [component, rest] = instances.split('/');
        auto [instance, module] = component.split(':');
        if (module.empty()) return attr;
        rewritten += "/" + instance.str() + ":" + symbol(module);
        owner = module;
        instances = rest;
      }
      if (local.contains('>')) {
        auto name = reference.take_front(reference.find_first_of(".["));
        auto found = ports.find(name.str());
        rewritten += ">";
        if (owner == oldRoot && found != ports.end())
          rewritten += found->second + reference.drop_front(name.size()).str();
        else
          rewritten += reference.str();
      }
      return b.getStringAttr(rewritten);
    }
    if (auto array = dyn_cast<ArrayAttr>(attr)) {
      SmallVector<Attribute> entries;
      for (auto entry : array) entries.push_back(retarget(entry));
      return b.getArrayAttr(entries);
    }
    if (auto dictionary = dyn_cast<DictionaryAttr>(attr)) {
      NamedAttrList updated;
      for (auto entry : dictionary)
        updated.set(entry.getName(), isRetainedAnnotationLiteral(entry.getName().getValue()) ?
            entry.getValue() : retarget(entry.getValue()));
      return updated.getDictionary(circuit.getContext());
    }
    return attr;
  };

  for (auto owner : owners) {
    auto name = b.getStringAttr(modules.at(owner.getName().str()));
    if (failed(SymbolTable::replaceAllSymbolUses(owner, name, circuit)))
      return reject("Cannot rename uses of the completed BlockDev stage");
    SymbolTable::setSymbolName(owner, name);
  }
  top->setAttr("portNames", b.getArrayAttr(updatedPortNames));
  circuit->setAttr("rawAnnotations", retarget(raw));
  circuit.setName(nextRoot);
  return success();
}
