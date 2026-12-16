// See LICENSE for license details.
#include "goldengate/TargetUtils.h"
#include "goldengate/AnnotationTargetIndex.h"
#include "goldengate/HierarchicalTargets.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/STLFunctionalExtras.h"
#include "llvm/ADT/StringMap.h"

using namespace circt::firrtl;

namespace {
// Select a typed local reference using CIRCT field IDs. Ports and internal
// declarations share the same bundle/vector path semantics.
bool selectField(FIRRTLBaseType &type, llvm::StringRef path,
                 uint64_t &fieldID, std::string &groundName,
                 std::string &error) {
  while (!path.empty()) {
    if (path.consume_front(".")) {
      auto end = path.find_first_of(".[");
      llvm::StringRef field = path.take_front(end);
      if (field.empty()) {
        error = "empty aggregate field in target";
        return false;
      }
      if (auto bundle = mlir::dyn_cast<BundleType>(type)) {
        auto index = bundle.getElementIndex(field);
        if (!index) {
          error = "target bundle field does not exist: " + field.str();
          return false;
        }
        fieldID += bundle.getFieldID(*index);
        type = bundle.getElements()[*index].type;
      } else if (auto vector = mlir::dyn_cast<FVectorType>(type)) {
        unsigned index;
        if (field.getAsInteger(10, index) ||
            index >= vector.getNumElements()) {
          error = "target vector index is invalid: " + field.str();
          return false;
        }
        fieldID += vector.getFieldID(index);
        type = vector.getElementType();
      } else {
        error = "target selects a field of a ground value";
        return false;
      }
      groundName += "_" + field.str();
      path = path.drop_front(field.size());
    } else if (path.consume_front("[")) {
      auto close = path.find(']');
      llvm::StringRef indexText = path.take_front(close);
      auto vector = mlir::dyn_cast<FVectorType>(type);
      unsigned index;
      if (!vector || close == llvm::StringRef::npos ||
          indexText.getAsInteger(10, index) ||
          index >= vector.getNumElements()) {
        error = "target vector index is invalid: " + indexText.str();
        return false;
      }
      fieldID += vector.getFieldID(index);
      type = vector.getElementType();
      groundName += "_" + indexText.str();
      path = path.drop_front(close + 1);
    } else {
      error = "invalid aggregate target path";
      return false;
    }
  }
  return true;
}
} // namespace

static std::optional<goldengate::GGTarget> resolveAnnotationTargetImpl(
    CircuitOp circuit, llvm::StringRef spelling, std::string &error,
    llvm::function_ref<FModuleLike(llvm::StringRef)> findModule,
    llvm::function_ref<std::optional<unsigned>(FModuleLike, llvm::StringRef)> findPort) {
  if (!spelling.consume_front("~")) {
    error = "target must begin with '~'";
    return std::nullopt;
  }
  auto circuitAndLocal = spelling.split('|');
  if (circuitAndLocal.second.empty() ||
      circuitAndLocal.first != circuit.getName()) {
    error = "target has no module or names a different circuit";
    return std::nullopt;
  }
  auto moduleAndPort = circuitAndLocal.second.split('>');
  if (moduleAndPort.first.empty() || moduleAndPort.second.contains('>') ||
      moduleAndPort.first.contains('/')) {
    error = "hierarchical targets are not supported yet";
    return std::nullopt;
  }
  auto module = findModule(moduleAndPort.first);
  if (!module) {
    error = "target module does not exist: " + moduleAndPort.first.str();
    return std::nullopt;
  }
  if (moduleAndPort.second.empty())
    return goldengate::GGTarget{circuit, module, std::nullopt};
  llvm::StringRef portAndPath = moduleAndPort.second;
  auto firstField = portAndPath.find_first_of(".[");
  llvm::StringRef portName = portAndPath.take_front(firstField);
  if (auto port = findPort(module, portName)) {
    auto type = mlir::dyn_cast<FIRRTLBaseType>(module.getPortType(*port));
    if (!type) {
      error = "target port is not a FIRRTL base type: " + portName.str();
      return std::nullopt;
    }
    uint64_t fieldID = 0;
    std::string groundName = portName.str();
    if (!selectField(type, portAndPath.drop_front(portName.size()), fieldID,
                     groundName, error))
      return std::nullopt;
    return goldengate::GGTarget{circuit, module, *port, fieldID, std::move(groundName)};
  }
  error = "target port does not exist: " + portName.str();
  return std::nullopt;
}

std::optional<goldengate::GGTarget>
goldengate::resolveAnnotationTarget(CircuitOp circuit, llvm::StringRef spelling,
                                    std::string &error) {
  return resolveAnnotationTargetImpl(circuit, spelling, error,
      [&](llvm::StringRef name) -> FModuleLike {
        for (auto &op : circuit.getBodyBlock()->getOperations())
          if (auto module = mlir::dyn_cast<FModuleLike>(&op);
              module && module.getModuleName() == name)
            return module;
        return {};
      },
      [](FModuleLike module, llvm::StringRef name) -> std::optional<unsigned> {
        for (unsigned i = 0, n = module.getNumPorts(); i != n; ++i)
          if (module.getPortName(i) == name)
            return i;
        return std::nullopt;
      });
}

struct goldengate::AnnotationTargetIndex::Impl {
  CircuitOp circuit;
  llvm::StringMap<FModuleLike> modules;
  llvm::DenseMap<mlir::Operation *, llvm::StringMap<unsigned>> ports;
};

goldengate::AnnotationTargetIndex::AnnotationTargetIndex(CircuitOp circuit)
    : impl(std::make_unique<Impl>()) {
  impl->circuit = circuit;
  for (auto &op : circuit.getBodyBlock()->getOperations())
    if (auto module = mlir::dyn_cast<FModuleLike>(&op))
      // Match the legacy resolver's first-declaration semantics, including
      // malformed input inspected before a separate symbol verifier rejects it.
      impl->modules.try_emplace(module.getModuleName(), module);
}

goldengate::AnnotationTargetIndex::~AnnotationTargetIndex() = default;

std::optional<goldengate::GGTarget>
goldengate::AnnotationTargetIndex::resolve(llvm::StringRef spelling,
                                          std::string &error) {
  return resolveAnnotationTargetImpl(impl->circuit, spelling, error,
      [&](llvm::StringRef name) -> FModuleLike {
        auto found = impl->modules.find(name);
        return found == impl->modules.end() ? FModuleLike() : found->second;
      },
      [&](FModuleLike module, llvm::StringRef name) -> std::optional<unsigned> {
        auto inserted = impl->ports.try_emplace(module.getOperation());
        auto &ports = inserted.first->second;
        if (inserted.second)
          for (unsigned i = 0, n = module.getNumPorts(); i != n; ++i)
            ports.try_emplace(module.getPortName(i), i);
        auto found = ports.find(name);
        return found == ports.end() ? std::nullopt
                                    : std::optional<unsigned>(found->second);
      });
}

mlir::Operation *goldengate::resolveInternalAnnotationTarget(
    CircuitOp circuit, llvm::StringRef spelling, std::string &error) {
  llvm::StringRef target = spelling;
  if (!target.consume_front("~")) {
    error = "target must begin with '~'";
    return nullptr;
  }
  auto circuitAndLocal = target.split('|');
  auto moduleAndRef = circuitAndLocal.second.split('>');
  if (circuitAndLocal.first != circuit.getName() ||
      moduleAndRef.first.empty() || moduleAndRef.second.empty() ||
      moduleAndRef.first.contains('/') ||
      moduleAndRef.second.find_first_of(".[]>/") != llvm::StringRef::npos) {
    error = "target is not a local declaration reference";
    return nullptr;
  }
  std::string moduleError;
  std::string moduleTarget = "~" + circuit.getName().str() + "|" +
                             moduleAndRef.first.str();
  auto resolved = resolveAnnotationTarget(circuit, moduleTarget, moduleError);
  if (!resolved) {
    error = moduleError;
    return nullptr;
  }
  mlir::Operation *match = nullptr;
  bool ambiguous = false;
  resolved->module.getOperation()->walk([&](mlir::Operation *op) {
    if (!mlir::isa<NodeOp, WireOp, RegOp, RegResetOp, MemOp, PrintFOp>(op))
      return;
    auto name = op->getAttrOfType<mlir::StringAttr>("name");
    if (!name || name.getValue() != moduleAndRef.second)
      return;
    if (match)
      ambiguous = true;
    match = op;
  });
  if (ambiguous) {
    error = "target declaration name is ambiguous: " +
            moduleAndRef.second.str();
    return nullptr;
  }
  if (!match)
    error = "target declaration does not exist: " +
            moduleAndRef.second.str();
  return match;
}

std::optional<goldengate::GGInternalTarget>
goldengate::resolveInternalFieldTarget(CircuitOp circuit,
                                        llvm::StringRef spelling,
                                        std::string &error) {
  auto split = spelling.split('>');
  auto local = split.second;
  auto root = local.take_front(local.find_first_of(".["));
  auto *op = resolveInternalAnnotationTarget(
      circuit, split.first.str() + ">" + root.str(), error);
  if (!op)
    return std::nullopt;
  // Memory references need separate multi-result/data-field target handling.
  if (!mlir::isa<NodeOp, WireOp, RegOp, RegResetOp>(op)) {
    error = "target is not a wire, node, or register";
    return std::nullopt;
  }
  auto type = mlir::dyn_cast<FIRRTLBaseType>(op->getResult(0).getType());
  uint64_t fieldID = 0;
  std::string groundName = root.str();
  if (!type || !selectField(type, local.drop_front(root.size()), fieldID,
                            groundName, error))
    return std::nullopt;
  return GGInternalTarget{op->getParentOfType<FModuleOp>(), op, fieldID, type};
}

bool goldengate::isScalarClockAnnotationTarget(CircuitOp circuit,
                                               llvm::StringRef spelling) {
  std::string diagnostic;
  // Validate every instance edge before resolving the retained local identity.
  // Clock-output internalization preserves the exact former observation path.
  auto selected = resolveHierarchicalReference(circuit, spelling, diagnostic);
  if (!selected) return false;
  spelling = selected->localTarget;
  auto port = resolveAnnotationTarget(circuit, spelling, diagnostic);
  if (port && port->port && port->fieldID.value_or(0) == 0 &&
      mlir::isa<ClockType>(port->module.getPortType(*port->port)))
    return true;
  auto *declaration = resolveInternalAnnotationTarget(circuit, spelling, diagnostic);
  return declaration && declaration->getNumResults() == 1 &&
         mlir::isa<ClockType>(declaration->getResult(0).getType());
}
