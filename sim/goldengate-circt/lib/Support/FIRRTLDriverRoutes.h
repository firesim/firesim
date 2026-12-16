// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include "circt/Dialect/FIRRTL/FIRRTLUtils.h"
#include "llvm/ADT/StringSet.h"
#include <functional>
#include <map>
#include <set>
namespace goldengate::detail {
using namespace mlir;
using namespace circt::firrtl;
using Ref=circt::FieldRef;
struct DriverRoutes {
  CircuitOp circuit;
  std::map<std::string, FModuleOp> modules;
  std::map<Operation *, std::map<Ref, SmallVector<Ref>>> drivers;
  DriverRoutes(CircuitOp c) : circuit(c) {
    for (auto m : c.getOps<FModuleOp>()) modules[m.getName().str()] = m;
  }
  FModuleOp find(StringRef name) {
    auto it = modules.find(name.str());
    return it == modules.end() ? FModuleOp{} : it->second;
  }
  std::optional<unsigned> port(FModuleOp m, StringRef name) {
    if (m) for (auto [i, p] : llvm::enumerate(m.getPorts())) if (p.name == name) return i;
    return std::nullopt;
  }
  void flatten(Type type, Ref lhs, Ref rhs, bool flip,
      const std::function<void(Ref, Ref)> &visit) {
    if (auto bundle = dyn_cast<BundleType>(type)) {
      for (auto [i, field] : llvm::enumerate(bundle.getElements())) {
        auto id = bundle.getFieldID(i);
        flatten(field.type, lhs.getSubField(id), rhs.getSubField(id), flip ^ field.isFlip, visit);
      }
    } else if (auto vector = dyn_cast<FVectorType>(type)) {
      for (unsigned i = 0; i < vector.getNumElements(); ++i) {
        auto id = vector.getFieldID(i);
        flatten(vector.getElementType(), lhs.getSubField(id), rhs.getSubField(id), flip, visit);
      }
    } else visit(flip ? rhs : lhs, flip ? lhs : rhs);
  }
  void collect(FModuleOp owner) {
    if (drivers.count(owner)) return;
    auto &map = drivers[owner];
    owner.walk([&](Operation *op) {
      if (isa<ConnectOp, StrictConnectOp>(op))
        flatten(op->getOperand(0).getType(), getFieldRefFromValue(op->getOperand(0)),
            getFieldRefFromValue(op->getOperand(1)), false,
            [&](Ref dest, Ref src) { map[dest].push_back(src); });
    });
  }
  Ref driver(FModuleOp owner, Ref dest) {
    collect(owner);
    auto it = drivers[owner].find(dest);
    return it != drivers[owner].end() && it->second.size() == 1 ? it->second.front() : Ref{};
  }
  bool direct(FModuleOp owner, Value dest, Value src) {
    if (!dest || !src || dest.getType() != src.getType()) return false;
    bool valid = true;
    flatten(dest.getType(), getFieldRefFromValue(dest), getFieldRefFromValue(src), false,
        [&](Ref d, Ref s) { valid &= driver(owner, d) == s; });
    return valid;
  }
  bool path(FModuleOp target, SmallVectorImpl<InstanceOp> &out) {
    llvm::StringSet<> active;
    std::map<std::string, unsigned> counts;
    std::map<std::string, SmallVector<InstanceOp>> paths;
    bool cycle = false;
    std::function<unsigned(FModuleOp)> visit = [&](FModuleOp m) {
      auto name = m.getName().str();
      if (counts.count(name)) return counts[name];
      if (!active.insert(name).second) { cycle = true; return 2u; }
      unsigned count = m == target;
      SmallVector<InstanceOp> first;
      for (auto instance : m.getOps<InstanceOp>()) if (auto child = find(instance.getModuleName())) {
        auto n = visit(child);
        if (n && first.empty()) { first.push_back(instance); llvm::append_range(first, paths[child.getName().str()]); }
        count = std::min(2u, count + n);
      }
      active.erase(name); counts[name] = count; paths[name] = std::move(first);
      return count;
    };
    auto top = find(circuit.getName());
    if (!top || !target || visit(top) != 1 || cycle) return false;
    out = paths[top.getName().str()]; return true;
  }
  bool clocks(FModuleOp target, StringRef clockName = "hostClock",
              StringRef resetName = "hostReset") {
    SmallVector<InstanceOp> instances;
    if (!path(target, instances)) return false;
    auto top = find(circuit.getName());
    auto clock = port(top, clockName), reset = port(top, resetName);
    if (!clock || !reset || top.getPortDirection(*clock) != Direction::In ||
        top.getPortDirection(*reset) != Direction::In) return false;
    Value clk = top.getArgument(*clock), rst = top.getArgument(*reset);
    if (clk.getType() != ClockType::get(circuit.getContext()) ||
        rst.getType() != UIntType::get(circuit.getContext(), 1)) return false;
    for (auto instance : instances) {
      auto child = find(instance.getModuleName());
      auto c = port(child, "hostClock"), r = port(child, "hostReset");
      if (!c) c = port(child, "clock");
      if (!r) r = port(child, "reset");
      auto parent = instance->getParentOfType<FModuleOp>();
      if (!c || !r || child.getPortDirection(*c) != Direction::In ||
          child.getPortDirection(*r) != Direction::In ||
          !direct(parent, instance.getResult(*c), clk) ||
          !direct(parent, instance.getResult(*r), rst)) return false;
      clk = child.getArgument(*c); rst = child.getArgument(*r);
    }
    return true;
  }
  // Follow complete input forwarding to one allocated adapter port.
  bool input(FModuleOp owner, StringRef name, FModuleOp target, unsigned endpoint) {
    auto index = port(owner, name);
    if (!index || owner.getPortDirection(*index) != Direction::In) return false;
    Value value = owner.getArgument(*index);
    std::set<std::pair<Operation *, unsigned>> seen;
    while (value) {
      auto argument = dyn_cast<BlockArgument>(value);
      if (!argument || !seen.emplace(owner, argument.getArgNumber()).second) return false;
      Value dest; unsigned matches = 0;
      owner.walk([&](Operation *op) {
        if (isa<ConnectOp, StrictConnectOp>(op) && getFieldRefFromValue(op->getOperand(1)) == getFieldRefFromValue(value)) {
          dest = op->getOperand(0); ++matches;
        }
      });
      auto result = dyn_cast_or_null<OpResult>(dest);
      auto instance = result ? dyn_cast<InstanceOp>(result.getOwner()) : InstanceOp{};
      auto child = instance ? find(instance.getModuleName()) : FModuleOp{};
      if (matches != 1 || !child || child.getPortDirection(result.getResultNumber()) != Direction::In || !direct(owner, dest, value)) return false;
      if (child == target) return result.getResultNumber() == endpoint;
      owner = child; value = owner.getArgument(result.getResultNumber());
    }
    return false;
  }
  // Follow aggregate output forwarding. An observation ends at the token
  // wrapper's block argument, whose individual lane drivers are checked below.
  Value output(Value value, FModuleOp target = {}, unsigned endpoint = 0) {
    SmallVector<Value> seen;
    while (value) {
      if (llvm::is_contained(seen, value)) return {};
      seen.push_back(value);
      auto owner = cast<FModuleOp>(value.getParentBlock()->getParentOp());
      Value src; unsigned matches = 0;
      owner.walk([&](Operation *op) {
        if (isa<ConnectOp, StrictConnectOp>(op) && getFieldRefFromValue(op->getOperand(0)) == getFieldRefFromValue(value)) {
          src = op->getOperand(1); ++matches;
        }
      });
      if (matches) {
        if (matches != 1 || !direct(owner, value, src)) return {};
        value = src; continue;
      }
      auto instance = value.getDefiningOp<InstanceOp>();
      if (!instance) return !target && isa<BlockArgument>(value) ? value : Value{};
      auto child = find(instance.getModuleName());
      unsigned index = cast<OpResult>(value).getResultNumber();
      if (!child || child.getPortDirection(index) != Direction::Out) return {};
      if (child == target) return index == endpoint ? value : Value{};
      value = child.getArgument(index);
    }
    return {};
  }
  bool trace(Ref value, Ref expected) {
    std::set<Ref> seen;
    while(value && seen.insert(value).second) {
      if(value==expected)return true;
      auto owner=dyn_cast<FModuleOp>(value.getValue().getParentBlock()->getParentOp());
      if(!owner)return false;
      collect(owner);auto it=drivers[owner].find(value);
      if(it!=drivers[owner].end()) {
        if(it->second.size()!=1)return false;
        value=it->second.front();continue;
      }
      if(auto argument=dyn_cast<BlockArgument>(value.getValue())) {
        SmallVector<InstanceOp> instances;
        if(!path(owner,instances)||instances.empty())return false;
        value=Ref(instances.back().getResult(argument.getArgNumber()),value.getFieldID());
      } else if(auto result=dyn_cast<OpResult>(value.getValue())) {
        auto instance=dyn_cast<InstanceOp>(result.getOwner());
        auto child=instance?find(instance.getModuleName()):FModuleOp{};
        if(!child)return false;
        value=Ref(child.getArgument(result.getResultNumber()),value.getFieldID());
      } else return false;
    }
    return false;
  }
  bool decoded(Value transport,Value bank) {
    if(!transport||!bank||transport.getType()!=bank.getType())return false;
    bool ok=true;flatten(transport.getType(),getFieldRefFromValue(transport),
        getFieldRefFromValue(bank),false,[&](Ref dest,Ref src){ok &= trace(dest,src);});
    return ok;
  }

};

} // namespace goldengate::detail
