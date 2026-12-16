// See LICENSE for license details.
#include "goldengate/CombDependencyAnalysis.h"
#include "goldengate/ExternalModuleDependencies.h"
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include "circt/Dialect/FIRRTL/FIRRTLUtils.h"
#include "llvm/ADT/APSInt.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/StringMap.h"
#include <algorithm>
#include <map>
#include <set>
#include <tuple>

using namespace circt::firrtl;
using namespace mlir;

namespace {
using PortField = std::pair<unsigned, unsigned>;
using ModulePortField = std::tuple<Operation *, unsigned, unsigned>;

struct Blocker {
  std::string message;
  bool opaque;
  Blocker(std::string message, bool opaque = false)
      : message(std::move(message)), opaque(opaque) {}
  bool operator<(const Blocker &other) const {
    return std::tie(message, opaque) < std::tie(other.message, other.opaque);
  }
};

struct Trace {
  // Input order follows CheckCombLoops' simplified named-signal graph.
  std::vector<PortField> inputPorts;
  std::set<Blocker> blockers;
  // CheckCombLoops' simplified port graph also retains intermediate output
  // ports. FAME clock metadata checks that complete set, not only inputs.
  std::set<unsigned> declaredPorts;
};

class LocalPortTracer {
public:
  explicit LocalPortTracer(FModuleOp module, bool retainPorts = false)
      : module(module), retainPorts(retainPorts) {
    auto circuit = module->getParentOfType<CircuitOp>();
    for (auto &op : circuit.getBodyBlock()->getOperations())
      if (auto child = dyn_cast<FModuleLike>(&op))
        modules[child.getModuleName()] = child;
  }

  Trace trace(unsigned port) {
    return tracePort(module, port, 0);
  }

private:
  struct ExternalSelection {
    InstanceOp instance;
    FExtModuleOp module;
    unsigned port;
    uint64_t lo, width;
  };
  // Preserve a static bit selection through local identity nodes/wires and
  // nested extracts. Other expressions retain the existing conservative path.
  // No contract means the existing unresolved-blackbox behavior is unchanged.
  std::optional<ExternalSelection> externalSelection(
      FModuleOp current, Value value, uint64_t lo, uint64_t width,
      DenseSet<circt::FieldRef> &active) {
    indexDrivers(current);
    auto &map = drivers[current.getOperation()];
    while (true) {
      auto field = getFieldRefFromValue(value);
      if (field.getFieldID() || !active.insert(field).second)
        return std::nullopt;
      if (auto driven = map.find(field); driven != map.end()) {
        if (driven->second.size() != 1 || driven->second.front().getFieldID())
          return std::nullopt;
        value = driven->second.front().getValue();
        continue;
      }
      auto *op = field.getValue().getDefiningOp();
      if (auto node = dyn_cast_or_null<NodeOp>(op)) {
        value = node.getInput();
        continue;
      }
      if (auto bits = dyn_cast_or_null<BitsPrimOp>(op)) {
        uint64_t length = uint64_t(bits.getHi()) - bits.getLo() + 1;
        if (lo > length || width > length - lo)
          return std::nullopt;
        lo += bits.getLo();
        value = bits.getInput();
        continue;
      }
      auto instance = dyn_cast_or_null<InstanceOp>(op);
      if (!instance)
        return std::nullopt;
      auto child = modules.find(instance.getModuleName());
      auto external = child == modules.end()
                          ? FExtModuleOp()
                          : dyn_cast<FExtModuleOp>(child->second.getOperation());
      unsigned port = cast<OpResult>(field.getValue()).getResultNumber();
      if (!external ||
          !external->hasAttr(goldengate::externalDependencyAttribute) ||
          external.getPortDirection(port) != Direction::Out)
        return std::nullopt;
      return ExternalSelection{instance, external, port, lo, width};
    }
  }
  Trace tracePort(FModuleOp current, unsigned port, unsigned fieldID) {
    indexDrivers(current);
    if (foreignConnectModules.contains(current.getOperation()))
      return {{}, {current.getName().str() + ":unsupported foreign connect"}};
    if (conditionalModules.contains(current.getOperation()))
      return {{}, {current.getName().str() +
                   ":unresolved when semantics; run FIRRTL ExpandWhens"}};
    ModulePortField key{current.getOperation(), port, fieldID};
    if (auto cached = portCache.find(key); cached != portCache.end())
      return cached->second;
    if (!activePorts.insert(key).second)
      return {{}, {current.getName().str() + ":recursive module port"}};
    DenseSet<circt::FieldRef> active;
    Trace result = traceValue(current, current.getBodyBlock()->getArgument(port),
                              active, fieldID);
    orderInputs(current, current.getBodyBlock()->getArgument(port), fieldID, result);
    activePorts.erase(key);
    portCache.emplace(key, result);
    return result;
  }

  // CheckCombLoops creates vertices for declared electrical signals, while
  // primitive expressions contribute ordered edges directly to their named
  // references. Counting every SSA operation as a vertex would give casts and
  // inline muxes extra depth, changing Scala's breadth-first port order.
  static bool isNamedSignal(circt::FieldRef field) {
    auto value = field.getValue();
    if (isa<BlockArgument>(value))
      return true;
    auto *op = value.getDefiningOp();
    return op && isa<NodeOp, WireOp, RegOp, RegResetOp, InstanceOp, MemOp,
                     circt::chirrtl::MemoryPortOp>(op);
  }

  void orderInputs(FModuleOp current, Value value, unsigned fieldID,
                   Trace &result) {
    const auto &graph = edges[current.getOperation()];
    auto root = getFieldRefFromValue(value).getSubField(fieldID);
    SmallVector<circt::FieldRef> queue{root};
    DenseSet<circt::FieldRef> visited;
    visited.insert(root);
    std::vector<PortField> ordered;
    for (size_t next = 0; next < queue.size(); ++next) {
      // Expand each inline expression depth first, as getExprDeps does,
      // before enqueuing its named references at the next graph depth.
      DenseSet<circt::FieldRef> expressions;
      auto enqueue = [&](circt::FieldRef source) {
        SmallVector<circt::FieldRef> pending{source};
        while (!pending.empty()) {
          auto field = pending.pop_back_val();
          if (isNamedSignal(field)) {
            if (!visited.insert(field).second)
              continue;
            queue.push_back(field);
            if (auto arg = dyn_cast<BlockArgument>(field.getValue());
                arg && arg.getOwner() == current.getBodyBlock()) {
              PortField input{arg.getArgNumber(), field.getFieldID()};
              if (llvm::is_contained(result.inputPorts, input))
                ordered.push_back(input);
            }
            continue;
          }
          if (!expressions.insert(field).second)
            continue;
          auto sources = graph.find(field);
          if (sources != graph.end())
            // Reverse the push order to retain the recursive walk's ordered
            // inline expansion before the named-signal breadth-first step.
            for (auto next : llvm::reverse(sources->second))
              pending.push_back(next);
        }
      };
      // Enqueuing can grow queue; copy the current field before doing so.
      auto field = queue[next];
      auto sources = graph.find(field);
      if (sources != graph.end())
        for (auto source : sources->second)
          enqueue(source);
    }
    if (ordered.size() != result.inputPorts.size())
      result.blockers.insert(current.getName().str() +
                             ":incomplete dependency graph");
    result.inputPorts = std::move(ordered);
  }

  void indexDrivers(FModuleOp current) {
    if (!indexed.insert(current.getOperation()).second)
      return;
    current.walk([&](WhenOp) {
      conditionalModules.insert(current.getOperation());
    });
    auto indexConnect = [&](Value dest, Value src) {
      auto type = dyn_cast<FIRRTLType>(dest.getType());
      if (!type) {
        foreignConnectModules.insert(current.getOperation());
        return;
      }
      auto destRef = getFieldRefFromValue(dest);
      auto srcRef = getFieldRefFromValue(src);
      // Legal FIRRTL connects have matching aggregate layouts, even when
      // their ground widths differ. Project both ends to the same leaf ID.
      // This also detects overlapping whole-bundle and individual-field
      // assignments as multiple drivers, rather than silently preferring one.
      walkGroundTypes(type,
                      [&](uint64_t fieldID, FIRRTLBaseType, bool flipped) {
        auto sink = destRef.getSubField(fieldID);
        auto source = srcRef.getSubField(fieldID);
        // ExpandConnects reverses the leaf assignment under a flipped field.
        // StrictConnect is passive; ordinary Connect can contain flips.
        if (flipped)
          std::swap(sink, source);
        drivers[current.getOperation()][sink].push_back(source);
      });
    };
    current.walk([&](StrictConnectOp op) {
      indexConnect(op.getDest(), op.getSrc());
    });
    current.walk([&](ConnectOp op) {
      indexConnect(op.getDest(), op.getSrc());
    });
  }

  Trace traceValue(FModuleOp current, Value value,
                   DenseSet<circt::FieldRef> &active,
                   unsigned subFieldID = 0) {
    // FIRRTL subfield/subindex operations may be recreated at each use.
    // Their SSA results differ, but the root value and field ID identify the
    // same electrical field. Keep drivers, memoization, and cycle detection
    // on that stable FIRRTL field identity.
    auto fieldRef = getFieldRefFromValue(value).getSubField(subFieldID);
    auto &cachedValues = valueCache[current.getOperation()];
    if (auto cached = cachedValues.find(fieldRef);
        cached != cachedValues.end())
      return cached->second;

    // Store the suspended DFS on the heap. Assertion aggregation produces
    // valid FIRRTL expression chains far deeper than the native thread stack.
    // Finish each source before its next sibling, retaining both memoization
    // and the original ordered dependency/cycle semantics.
    struct Frame {
      circt::FieldRef field;
      SmallVector<circt::FieldRef> sources;
      size_t next = 0;
      Trace result;
    };
    auto merge = [](Trace &result, const Trace &other) {
      for (PortField input : other.inputPorts)
        if (!llvm::is_contained(result.inputPorts, input))
          result.inputPorts.push_back(input);
      result.blockers.insert(other.blockers.begin(), other.blockers.end());
      result.declaredPorts.insert(other.declaredPorts.begin(),
                                  other.declaredPorts.end());
    };
    auto frameFor = [&](circt::FieldRef field) {
      Frame frame{field, {}, 0, {}};
      active.insert(field);
      frame.result = traceValueSources(current, field, frame.sources);
      return frame;
    };
    std::vector<Frame> pending;
    pending.push_back(frameFor(fieldRef));
    while (true) {
      auto &frame = pending.back();
      if (frame.next != frame.sources.size()) {
        auto source = frame.sources[frame.next++];
        if (auto cached = cachedValues.find(source);
            cached != cachedValues.end()) {
          merge(frame.result, cached->second);
        } else if (active.contains(source)) {
          frame.result.blockers.insert(current.getName().str() +
                                       ":combinational cycle");
          if (auto arg = dyn_cast<BlockArgument>(source.getValue());
              retainPorts && arg && arg.getOwner() == current.getBodyBlock())
            frame.result.declaredPorts.insert(arg.getArgNumber());
        } else {
          pending.push_back(frameFor(source));
        }
        continue;
      }
      active.erase(frame.field);
      cachedValues[frame.field] = frame.result;
      Trace result = std::move(frame.result);
      pending.pop_back();
      if (pending.empty())
        return result;
      merge(pending.back().result, result);
    }
  }

  // Resolve only the immediate electrical sources. Hierarchical ports are
  // still summarized through tracePort; local expression depth is handled by
  // traceValue's explicit DFS frames rather than recursive C++ calls.
  Trace traceValueSources(FModuleOp current, circt::FieldRef fieldRef,
                          SmallVector<circt::FieldRef> &pendingSources) {
    Trace result;
    if (auto arg = dyn_cast<BlockArgument>(fieldRef.getValue()); retainPorts &&
        arg && arg.getOwner() == current.getBodyBlock())
      result.declaredPorts.insert(arg.getArgNumber());
    // FIRRTL registers have a connect on the D side. Their result is the Q
    // side, so check this before looking up connects or a synchronous path
    // will be incorrectly counted as combinational.
    if (auto *def = fieldRef.getValue().getDefiningOp();
        def && isa<RegOp, RegResetOp>(def)) {
      return result;
    }
    auto mergeSource = [&](Value source, unsigned sourceFieldID = 0) {
      auto ref = getFieldRefFromValue(source).getSubField(sourceFieldID);
      auto &sources = edges[current.getOperation()][fieldRef];
      if (!llvm::is_contained(sources, ref))
        sources.push_back(ref);
      pendingSources.push_back(ref);
    };
    indexDrivers(current);
    auto &moduleDrivers = drivers[current.getOperation()];
    auto driver = moduleDrivers.find(fieldRef);
    if (driver != moduleDrivers.end()) {
      if (driver->second.size() != 1)
        result.blockers.insert(current.getName().str() +
            ":unresolved last-connect semantics; run FIRRTL ExpandWhens");
      else {
        auto source = driver->second.front();
        mergeSource(source.getValue(), source.getFieldID());
      }
    } else if (auto arg = dyn_cast<BlockArgument>(fieldRef.getValue())) {
      unsigned port = arg.getArgNumber();
      if (arg.getOwner() == current.getBodyBlock() &&
          current.getPortDirection(port) == Direction::In)
        result.inputPorts.push_back({port, fieldRef.getFieldID()});
      else
        result.blockers.insert(current.getName().str() + ":undriven output");
    } else if (auto *op = fieldRef.getValue().getDefiningOp()) {
      // Map internal instance outputs through their child's input ports,
      // then follow the corresponding driven instance inputs. Preserve the
      // selected aggregate field across both sides of the instance boundary.
      if (auto instance = dyn_cast<InstanceOp>(op)) {
        unsigned port = cast<OpResult>(fieldRef.getValue()).getResultNumber();
        auto child = modules.find(instance.getModuleName());
        if (child == modules.end() ||
            child->second.getPortDirection(port) != Direction::Out) {
          result.blockers.insert(current.getName().str() + ":unresolved instance " +
                                 instance.getModuleName().str());
        } else if (auto body = dyn_cast<FModuleOp>(child->second.getOperation())) {
          auto childTrace = tracePort(body, port, fieldRef.getFieldID());
          result.blockers.insert(childTrace.blockers.begin(),
                                 childTrace.blockers.end());
          for (auto [inputPort, inputFieldID] : childTrace.inputPorts)
            mergeSource(instance.getResult(inputPort), inputFieldID);
        } else if (auto external = dyn_cast<FExtModuleOp>(child->second.getOperation());
                   external && external->hasAttr(goldengate::externalDependencyAttribute)) {
          SmallVector<unsigned> inputs; std::string error;
          auto width = goldengate::externalDependencyWidth(external.getPortType(port));
          if (!width || failed(goldengate::externalDependencyInputs(external, port, 0, *width, inputs, error)))
            result.blockers.insert(current.getName().str() + ":external contract " + error);
          else for (auto input : inputs) mergeSource(instance.getResult(input));
        } else if (auto external = dyn_cast<FExtModuleOp>(child->second.getOperation());
                   external && external.getDefname() == "plusarg_reader" &&
                   external.getNumPorts() == 1 &&
                   external.getPortName(0) == "out" &&
                   external.getPortDirection(0) == Direction::Out &&
                   isa<UIntType>(external.getPortType(0)) &&
                   cast<UIntType>(external.getPortType(0)).getWidth() > 0) {
          // Rocket's plusarg_reader has no target inputs: its output is a
          // configuration value initialized by $value$plusargs (DEFAULT in
          // synthesis). The immutable SFC RTL confirms that contract. Scala
          // CheckCombLoops therefore finds no input paths through this source.
          // Keep other blackboxes unresolved, including readers with inputs.
        } else {
          result.blockers.emplace(current.getName().str() + ":external " +
                                      instance.getModuleName().str(),
                                  isa<FExtModuleOp>(child->second.getOperation()));
        }
      } else if (auto memory = dyn_cast<MemOp>(op)) {
        // Recognize a read by its canonical memory port and field identity,
        // including nested bundle/vector selections. The original SSA value
        // may be a SubindexOp rather than the port's data SubfieldOp.
        auto port = fieldRef.getValue();
        auto type = cast<BundleType>(port.getType());
        if (!fieldRef.getFieldID()) {
          result.blockers.insert(current.getName().str() +
                                 ":unselected memory port");
        } else if (auto element = type.getElement(
                       type.getIndexForFieldID(fieldRef.getFieldID()));
                   element.isFlip && (element.name.getValue() == "data" ||
                                      element.name.getValue() == "rdata")) {
          // Stored bits are state. A zero-latency read can still depend on
          // this cycle's read address and enable. New read-under-write also
          // needs write-port dependencies, which remain explicitly unresolved.
          if (memory.getReadLatency() == 0) {
            // Scala's reader-port connectivity does not establish a contract
            // for combinational readwrite ports. Their write mode must not be
            // silently omitted from an apparently complete dependency set.
            if (element.name.getValue() == "rdata")
              result.blockers.emplace(current.getName().str() +
                                          ":asynchronous readwrite memory",
                                      /*opaque=*/true);
            if (memory.getRuw() == RUWAttr::New)
              result.blockers.insert(current.getName().str() +
                                     ":new read-under-write memory");
            // CheckCombLoops adds address and enable edges to an async read.
            // Resolve them directly from field IDs, without depending on the
            // presence or use-list order of SSA subfield operations.
            for (StringRef control : {"addr", "en"}) {
              if (auto index = type.getElementIndex(control))
                mergeSource(port, type.getFieldID(*index));
              else
                result.blockers.insert(current.getName().str() +
                                       ":incomplete memory read port");
            }
          }
        } else {
          // A memory input field must have a resolved driver, found above.
          result.blockers.insert(current.getName().str() +
                                 ":undriven memory field");
        }
      } else if (auto bits = dyn_cast<BitsPrimOp>(op)) {
        DenseSet<circt::FieldRef> selected;
        auto external = externalSelection(current, bits.getInput(), bits.getLo(),
            uint64_t(bits.getHi()) - bits.getLo() + 1, selected);
        if (!external) mergeSource(bits.getInput());
        else {
          SmallVector<unsigned> inputs; std::string error;
          if (failed(goldengate::externalDependencyInputs(external->module,
                  external->port, external->lo, external->width, inputs, error)))
            result.blockers.insert(current.getName().str() + ":external contract " + error);
          else for (auto input : inputs) mergeSource(external->instance.getResult(input));
        }
      } else if (auto node = dyn_cast<NodeOp>(op)) {
        // Nodes preserve their input's aggregate layout. Forward the selected
        // field, rather than tracing the entire aggregate and losing the
        // individual field drivers (or adding unrelated input channels).
        mergeSource(node.getInput(), fieldRef.getFieldID());
      } else if (auto bundle = dyn_cast<BundleCreateOp>(op)) {
        // Constructed aggregates are electrical values, just like an
        // aggregate wire with one connect per field. Project a selected leaf
        // onto its operand and preserve the relative nested field identity.
        // Following every operand would add unrelated channel dependencies.
        auto type = cast<BundleType>(bundle.getResult().getType().base());
        if (auto fieldID = fieldRef.getFieldID()) {
          auto index = type.getIndexForFieldID(fieldID);
          mergeSource(bundle.getFields()[index], fieldID - type.getFieldID(index));
        } else {
          for (Value field : bundle.getFields())
            mergeSource(field);
        }
      } else if (auto vector = dyn_cast<VectorCreateOp>(op)) {
        auto type = cast<FVectorType>(vector.getResult().getType().base());
        if (auto fieldID = fieldRef.getFieldID()) {
          auto index = type.getIndexForFieldID(fieldID);
          mergeSource(vector.getFields()[index], fieldID - type.getFieldID(index));
        } else {
          for (Value field : vector.getFields())
            mergeSource(field);
        }
      } else if (auto mux = dyn_cast<MuxPrimOp>(op)) {
        // A selected mux result depends on its condition and the matching
        // field of each arm. Static selections have already been folded into
        // fieldRef, so traversing the immediate SubfieldOp would discard them.
        mergeSource(mux.getSel());
        mergeSource(mux.getHigh(), fieldRef.getFieldID());
        mergeSource(mux.getLow(), fieldRef.getFieldID());
      } else if (auto mux = dyn_cast<MultibitMuxOp>(op)) {
        // LowerTypes can represent a dynamic read as a multibit mux. Its
        // arms may still be aggregates: select the matching field in each
        // reachable arm, rather than adding sibling channel dependencies.
        auto arms = mux.getInputs();
        uint64_t count = arms.size();
        auto traceArm = [&](uint64_t index) {
          // CIRCT stores arms highest index first. Keep the original arm
          // count when mapping an index after bounding the reachable range.
          mergeSource(arms[arms.size() - 1 - index], fieldRef.getFieldID());
        };
        if (auto constant = mux.getIndex().getDefiningOp<ConstantOp>()) {
          auto index = constant.getValue().getLimitedValue(count);
          if (index < count)
            traceArm(index);
          else
            result.blockers.insert(current.getName().str() +
                                   ":out-of-range multibit mux selection");
        } else if (!count) {
          result.blockers.insert(current.getName().str() +
                                 ":zero-input multibit mux selection");
        } else {
          mergeSource(mux.getIndex());
          auto width = mux.getIndex().getType().base().getWidthOrSentinel();
          if (width >= 0 && width < 64)
            count = std::min<uint64_t>(count, uint64_t{1} << width);
          for (auto index = count; index > 0; --index)
            traceArm(index - 1);
        }
      } else if (auto access = dyn_cast<SubaccessOp>(op)) {
        // Dynamic reads select the same relative field from every reachable
        // vector element. Tracing the whole vector loses its leaf drivers and
        // can introduce unrelated bundle fields. Static selections following
        // this access are already represented by fieldRef's relative field ID.
        auto vector = access.getInput().getType().base();
        auto count = vector.getNumElements();
        auto traceElement = [&](unsigned index) {
          mergeSource(access.getInput(),
                      vector.getFieldID(index) + fieldRef.getFieldID());
        };
        if (auto constant = access.getIndex().getDefiningOp<ConstantOp>()) {
          auto index = constant.getValue().getLimitedValue(count);
          if (index < count)
            traceElement(index);
          else
            result.blockers.insert(current.getName().str() +
                                   ":out-of-range vector selection");
        } else if (!count) {
          result.blockers.insert(current.getName().str() +
                                 ":zero-length vector selection");
        } else {
          mergeSource(access.getIndex());
          // A narrow index cannot select higher elements. Avoid dependencies
          // on unreachable fields even if they have no driver.
          auto width = access.getIndex().getType().base().getWidthOrSentinel();
          if (width >= 0 && width < 64)
            count = std::min<uint64_t>(count, uint64_t{1} << width);
          // SFC RemoveAccesses emits guarded connects in ascending index
          // order. ExpandWhens gives the last connect priority, hence the
          // resulting mux expression visits higher elements first.
          for (auto index = count; index > 0; --index)
            traceElement(index - 1);
        }
      } else if (auto port = dyn_cast<circt::chirrtl::MemoryPortOp>(op)) {
        // A CHIRRTL memory port's data is stored state, while an asynchronous
        // read still follows its access index. Infer ports are read-only when
        // no connect drives any field of the data result. Keep write and
        // mixed-direction ports unresolved instead of treating their writes
        // as combinational reads.
        bool written = false;
        for (const auto &entry : moduleDrivers)
          if (entry.first.getValue() == port.getData()) {
            written = true;
            break;
          }
        auto direction = port.getDirection();
        if (written || direction == MemDirAttr::Write ||
            direction == MemDirAttr::ReadWrite) {
          result.blockers.insert(current.getName().str() +
                                 ":written memory port");
        } else if (auto access = port.getAccess()) {
          if (isa<circt::chirrtl::CombMemOp>(port.getMemory().getDefiningOp()))
            mergeSource(access.getIndex());
          else if (!isa<circt::chirrtl::SeqMemOp>(
                       port.getMemory().getDefiningOp()))
            result.blockers.insert(current.getName().str() +
                                   ":unrecognized memory port source");
        } else {
          result.blockers.insert(current.getName().str() +
                                 ":memory port without access");
        }
      } else if (isa<circt::chirrtl::CombMemOp,
                     circt::chirrtl::SeqMemOp>(op)) {
        result.blockers.insert(current.getName().str() + ":memory result");
      } else if (isa<WireOp>(op)) {
        result.blockers.insert(current.getName().str() + ":undriven wire");
      } else {
        // Casts and primitive expressions depend on every operand. Aggregate
        // expressions without an explicit field connect remain conservative.
        for (Value operand : op->getOperands())
          mergeSource(operand);
      }
    }
    return result;
  }

  FModuleOp module;
  bool retainPorts;
  llvm::StringMap<FModuleLike> modules;
  DenseSet<Operation *> indexed;
  DenseSet<Operation *> conditionalModules;
  DenseSet<Operation *> foreignConnectModules;
  // Module maps must retain stable references as tracing enters a child.
  std::map<Operation *,
           DenseMap<circt::FieldRef, SmallVector<circt::FieldRef>>> drivers;
  // Ordered electrical edges, including temporary inline-expression edges
  // which orderInputs collapses when constructing the named-signal BFS.
  std::map<Operation *,
           DenseMap<circt::FieldRef, SmallVector<circt::FieldRef>>> edges;
  std::map<Operation *, DenseMap<circt::FieldRef, Trace>> valueCache;
  std::map<ModulePortField, Trace> portCache;
  std::set<ModulePortField> activePorts;
};
} // namespace

std::optional<unsigned> goldengate::analyzeLocalChannelClockSource(
    FModuleOp module, unsigned clockPort, std::string &error) {
  if (clockPort >= module.getNumPorts() ||
      !isa<ClockType>(module.getPortType(clockPort))) {
    error = "channel clock is not a scalar model Clock port";
    return std::nullopt;
  }
  LocalPortTracer tracer(module, true);
  auto traced = tracer.trace(clockPort);
  if (!traced.blockers.empty()) {
    error = "unresolved channel clock connectivity: " + traced.blockers.begin()->message;
    return std::nullopt;
  }
  traced.declaredPorts.erase(clockPort);
  if (traced.declaredPorts.size() != 1 || traced.inputPorts.size() != 1 ||
      traced.inputPorts.front().second != 0 ||
      !isa<ClockType>(module.getPortType(traced.inputPorts.front().first))) {
    error = "channel clock must depend on exactly one scalar input Clock port";
    return std::nullopt;
  }
  return traced.inputPorts.front().first;
}

std::vector<goldengate::LocalChannelDependency>
goldengate::analyzeLocalChannelDependencies(
    FModuleOp module, llvm::ArrayRef<ModelChannelBinding> bindings) {
  LocalPortTracer tracer(module);
  std::vector<LocalChannelDependency> result;
  std::set<const ModelPortGroup *> seenOutputs;
  for (const auto &output : bindings) {
    if (output.portGroup->module != module ||
        output.portGroup->direction != Direction::Out ||
        !seenOutputs.insert(output.portGroup).second)
      continue;
    // InferModelPorts groups belong to module definitions. Repeated model
    // instances and fanout branches share the same dependency description,
    // while instance transports and physical state remain distinct.
    LocalChannelDependency dependency;
    dependency.outputChannel = output.portGroup->name;
    std::set<std::string> seenInputs;
    std::set<Blocker> blockers;
    for (unsigned port : output.instancePorts) {
      auto traced = tracer.trace(port);
      if (!traced.blockers.empty())
        dependency.unresolvedPorts.push_back(module.getPortName(port).str());
      blockers.insert(traced.blockers.begin(), traced.blockers.end());
      for (PortField source : traced.inputPorts)
        for (const auto &input : bindings) {
          if (input.portGroup->module != module ||
              input.portGroup->direction != Direction::In ||
              !llvm::is_contained(input.instancePorts, source.first))
            continue;
          if (seenInputs.insert(input.portGroup->name).second)
            dependency.inputChannels.push_back(input.portGroup->name);
        }
    }
    dependency.onlyOpaqueSources = !blockers.empty();
    for (const auto &blocker : blockers) {
      dependency.unresolvedCauses.push_back(blocker.message);
      dependency.onlyOpaqueSources &= blocker.opaque;
    }
    result.push_back(std::move(dependency));
  }
  return result;
}
