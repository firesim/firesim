// See LICENSE for license details.
// Input: an uninstantiated bridge wrapper with a decoded MCR bank.
// Port Lib.scala MCRFile through FIRRTL operations: independent AW/W capture,
// one outstanding read/write, selected register handshakes, and held responses.
// Annotation classes/constructors are retained; copied top ports transfer to the
// new top. Internal model/clock/channel targets retain their module identities.
// Reset clears transaction flags, never the captured IDs/data/indices. AW/AR
// len assertions are enabled only on handshake outside reset. W strobes, last,
// and metadata are deliberately ignored as in the executable Scala oracle.
// Output: local Nasti slave; global widget allocation/crossbar remain pending.
#include "goldengate/ClockBridgeControl.h"
#include "goldengate/CTCBridge.h"
#include "goldengate/BlockDevInstances.h"
#include "goldengate/RegisterBankAXI.h"
#include "goldengate/RegisterBankAXIAdapter.h"
#include "goldengate/PeekPokeMultiPortBank.h"
#include "goldengate/RetainedAnnotationLiterals.h"
#include "goldengate/FASEDModelStage.h"
#include "goldengate/UARTSerialEngine.h"
#include "goldengate/TSITokenEngine.h"
#include "goldengate/AutoCounterBridge.h"
#include "goldengate/CPUStreamCountBank.h"
#include "goldengate/NICMMIOBank.h"
#include "goldengate/ControlAddressDecode.h"
#include "goldengate/PrintBridgePayload.h"
#include "llvm/ADT/StringSet.h"
#include <set>
#include "mlir/IR/Builders.h"
#include "llvm/Support/MathExtras.h"
#include <functional>
#include <limits>
using namespace mlir;
using namespace circt::firrtl;

namespace {
// These bridges use the same Lib.scala MCRFile. Keep transport behavior shared;
// the bank size determines the captured index width and local address aliasing.
// LoadMem incrementally builds four sparse decoded banks; route each word
// to this same transport without changing the register/FIFO implementations.
struct DecodedBankGroup { llvm::StringRef name; ArrayRef<unsigned> words; };
LogicalResult mapBridgeControl(CircuitOp circuit, unsigned addressBits,
    unsigned idBits, unsigned bankWords, llvm::StringRef expectedTop,
    llvm::StringRef wrapperName, llvm::StringRef adapterName,
    llvm::StringRef bankPortName, llvm::StringRef controlPortName,
    std::string &error, ArrayRef<DecodedBankGroup> groups = {},
    FModuleOp helper = {}, bool validateOnly = false, FModuleOp *result = nullptr) {
  unsigned indexBits = llvm::Log2_64_Ceil(bankWords);
  auto reject = [&](llvm::StringRef s) { error = s.str(); return failure(); };
  if (addressBits < indexBits + 2 || idBits == 0)
    return reject("MCRFile control needs enough address bits for word selection and a nonzero ID width");
  if (!helper && circuit.getName() != expectedTop)
    return reject("MCRFile control needs the active decoded bridge wrapper");
  FModuleOp inner = helper;
  if (helper && helper->getParentOp() != circuit)
    return reject("MCRFile helper must belong to this circuit");
  for (auto m : circuit.getOps<FModuleLike>()) {
    if (m.getName() == wrapperName || m.getName() == adapterName)
      return reject("MCRFile control module already exists");
    if (!helper && m.getName() == circuit.getName()) inner = dyn_cast<FModuleOp>(m.getOperation());
  }
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!inner || !raw) return reject("MCRFile control requires a top and retained annotations");
  bool instantiated = false;
  circuit.walk([&](InstanceOp i) { instantiated |= i.getModuleName() == inner.getName(); });
  if (instantiated) return reject("MCRFile control requires an uninstantiated top");
  auto *ctx = circuit.getContext(); OpBuilder b(ctx); auto loc = circuit.getLoc();
  auto uint = [&](unsigned w) { return UIntType::get(ctx, w, false); };
  auto bit = uint(1);
  auto bundle = [&](std::initializer_list<BundleType::BundleElement> fields) {
    return BundleType::get(ctx, fields);
  };
  auto token = [&](FIRRTLBaseType payload) {
    return bundle({{b.getStringAttr("ready"), true, bit},
                   {b.getStringAttr("valid"), false, bit},
                   {b.getStringAttr("bits"), false, payload}});
  };
  auto words = FVectorType::get(token(uint(32)), bankWords);
  auto mcrType = bundle({{b.getStringAttr("read"), false, words},
                        {b.getStringAttr("write"), true, words},
                        {b.getStringAttr("wstrb"), true, uint(4)}});
  std::optional<unsigned> mcrPort, clockPort, resetPort;
  SmallVector<unsigned> bankPorts;
  for (auto [i, p] : llvm::enumerate(inner.getPorts())) {
    if (p.name.getValue() == controlPortName) return reject("MCRFile control port already exists");
    if (p.name.getValue() == bankPortName && p.type == mcrType && p.direction == Direction::Out) mcrPort = i;
    if (p.name.getValue() == "hostClock" && isa<ClockType>(p.type) && p.direction == Direction::In) clockPort = i;
    if (p.name.getValue() == "hostReset" && p.type == bit && p.direction == Direction::In) resetPort = i;
  }
  if (!groups.empty()) {
    SmallVector<bool> covered(bankWords, false);
    for (auto group : groups) {
      std::optional<unsigned> found;
      for (auto [i,p] : llvm::enumerate(inner.getPorts())) if (p.name == group.name) {
        auto type = dyn_cast<BundleType>(p.type);
        if (!type || p.direction != Direction::Out || type.getNumElements() != 2*group.words.size()+1)
          return reject("LoadMem decoded MCR bank has incompatible fields");
        for (auto word : group.words) {
          if (word >= bankWords || covered[word]) return reject("LoadMem MCR words overlap or exceed bank size");
          covered[word] = true;
          for (auto name : {"read", "write"}) {
            auto element = type.getElement(""+std::string(name)+"_"+std::to_string(word));
            if (!element || element->type != token(uint(32)) || element->isFlip != (StringRef(name)=="write"))
              return reject("LoadMem decoded MCR token has incompatible type or direction");
          }
        }
        auto strobe = type.getElement("wstrb");
        if (!strobe || !strobe->isFlip || strobe->type != uint(4)) return reject("LoadMem MCR strobe type differs");
        found = i;
      }
      if (!found) return reject("LoadMem decoded MCR bank is missing");
      bankPorts.push_back(*found);
    }
    if (!llvm::all_of(covered, [](bool v) { return v; })) return reject("LoadMem MCR bank has missing words");
    mcrPort = bankPorts.front();
  } else if (mcrPort) bankPorts.push_back(*mcrPort);
  if (!mcrPort || !clockPort || !resetPort)
    return reject("MCRFile control needs the expected decoded bank and host clock/reset ports");
  // This boundary is freshly created and has no target annotations. Reject any
  // unexpected reference rather than silently rebinding a decoded field to AXI.
  bool referenced = false;
  SmallVector<std::string> bankTargets;
  for (auto port : bankPorts) bankTargets.push_back("~"+circuit.getName().str()+"|"+inner.getName().str()+">"+inner.getPortName(port).str());
  std::function<void(Attribute)> check = [&](Attribute a) {
    if (auto s = dyn_cast<StringAttr>(a)) {
      auto v = s.getValue();
      for (auto &bankTarget : bankTargets)
        referenced |= v == bankTarget || v.starts_with(bankTarget + ".") || v.starts_with(bankTarget + "[");
    } else if (auto arr = dyn_cast<ArrayAttr>(a)) for (auto v : arr) check(v);
    else if (auto d = dyn_cast<DictionaryAttr>(a)) for (auto v : d) check(v.getValue());
  };
  check(raw);
  if (referenced) return reject("Bridge decoded MCR target cannot transfer to a Nasti field");

  if (validateOnly) return success();

  auto adapter = goldengate::detail::buildRegisterBankAXIAdapter(
      circuit, bankWords, addressBits, idBits, adapterName);
  auto nastiType = cast<BundleType>(adapter.getPortType(2));
  auto field = [&](Value v, llvm::StringRef n) -> Value { return b.create<SubfieldOp>(loc, v, n); };
  auto connect = [&](Value dest, Value src) { b.create<StrictConnectOp>(loc, dest, src); };

  SmallVector<PortInfo> ports; SmallVector<unsigned> copied;
  unsigned controlIndex = 0;
  for (auto [i,p] : llvm::enumerate(inner.getPorts())) {
    if (i == *mcrPort) { controlIndex=ports.size(); ports.push_back({b.getStringAttr(controlPortName),nastiType,Direction::In}); }
    else if (!llvm::is_contained(bankPorts,i)) ports.push_back(p);
    if (!llvm::is_contained(bankPorts,i)) copied.push_back(i);
  }
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper = b.create<FModuleOp>(loc, b.getStringAttr(wrapperName), inner.getConventionAttr(), ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim = b.create<InstanceOp>(loc, inner, "sim");
  auto crFile = b.create<InstanceOp>(loc, adapter, "crFile");
  unsigned outerIndex=0;
  for (auto [i,p] : llvm::enumerate(inner.getPorts())) {
    if (i == *mcrPort) { ++outerIndex; continue; }
    if (llvm::is_contained(bankPorts,i)) continue;
    Value external = wrapper.getBodyBlock()->getArgument(outerIndex++);
    b.create<ConnectOp>(loc, p.direction == Direction::In ? sim.getResult(i) : external,
        p.direction == Direction::In ? external : sim.getResult(i));
    if (i == *clockPort) connect(crFile.getResult(0),external);
    if (i == *resetPort) connect(crFile.getResult(1),external);
  }
  b.create<ConnectOp>(loc, crFile.getResult(2), wrapper.getBodyBlock()->getArgument(controlIndex));
  if (groups.empty()) b.create<ConnectOp>(loc, crFile.getResult(3), sim.getResult(*mcrPort));
  else for (auto [j,group] : llvm::enumerate(groups)) {
    Value bank=sim.getResult(bankPorts[j]);
    for (auto word : group.words) {
      Value rd=b.create<SubindexOp>(loc,field(crFile.getResult(3),"read"),word);
      Value wr=b.create<SubindexOp>(loc,field(crFile.getResult(3),"write"),word);
      b.create<ConnectOp>(loc,rd,field(bank,"read_"+std::to_string(word)));
      b.create<ConnectOp>(loc,field(bank,"write_"+std::to_string(word)),wr);
    }
    connect(field(bank,"wstrb"),field(crFile.getResult(3),"wstrb"));
  }
  if (result) *result = wrapper;
  // Standalone helpers retain the target circuit and all annotation identities.
  if (helper) return success();
  std::string oldPrefix = "~" + circuit.getName().str(), newPrefix = "~" + wrapperName.str();
  std::string modulePrefix = "|" + inner.getName().str() + ">";
  std::function<Attribute(Attribute)> retarget = [&](Attribute a) -> Attribute {
    if (auto s = dyn_cast<StringAttr>(a)) {
      auto v = s.getValue();
      if (v == oldPrefix) return b.getStringAttr(newPrefix);
      if (!v.consume_front(oldPrefix + "|")) return a;
      std::string suffix = "|" + v.str(); llvm::StringRef ref(suffix);
      if (ref.consume_front(modulePrefix)) {
        auto local = ref.take_front(ref.find_first_of(".["));
        for (auto i : copied) if (local == inner.getPortName(i)) {
          suffix.replace(0, modulePrefix.size(), "|" + wrapperName.str() + ">"); break;
        }
      }
      return b.getStringAttr(newPrefix + suffix);
    }
    if (auto arr = dyn_cast<ArrayAttr>(a)) { SmallVector<Attribute> vs; for (auto v : arr) vs.push_back(retarget(v)); return b.getArrayAttr(vs); }
    if (auto d = dyn_cast<DictionaryAttr>(a)) { NamedAttrList vs; for (auto v : d) vs.set(v.getName(),
        goldengate::isRetainedAnnotationLiteral(v.getName().getValue()) ? v.getValue() : retarget(v.getValue())); return vs.getDictionary(ctx); }
    return a;
  };
  circuit->setAttr("rawAnnotations", retarget(raw));
  circuit.setNameAttr(b.getStringAttr(wrapperName));
  return success();
}

} // namespace

// Requires: active, uninstantiated GGNICMMIOWrapper with the matching-mode
// NIC registry and matching decoded bank. Annotations consumed/produced: none;
// copied port targets transfer recursively, internal identities are preserved.
// Mutates: adds an MCRFile and wrapper, replaces the public decoded bank with
// Nasti. Analyses: registry/bank geometry; hierarchy analyses must be rebuilt.
// Output: verified local slave semantics; global allocation remains separate.
LogicalResult goldengate::mapNICBridgeControl(CircuitOp circuit,
    unsigned addressBits, unsigned idBits, std::string &error) {
  ControlMMIOWidget registry;
  const llvm::StringRef modules[]{"GGNICMMIOBank"};
  if (failed(deriveControlMMIOWidget(circuit, "SimpleNICBridgeModule_0",
          modules[0], modules, registry, error, Direction::Out)))
    return failure();
  if (registry.registerCount > std::numeric_limits<unsigned>::max()) {
    error = "NIC register count exceeds the supported MCR lane count";
    return failure();
  }
  if (circuit.getName() != "GGNICMMIOWrapper") {
    error = "NIC MCRFile control needs the active decoded wrapper";
    return failure();
  }
  FModuleOp top;
  for (auto m : circuit.getOps<FModuleOp>())
    if (m.getName() == circuit.getName()) top = m;
  if (!top) { error = "NIC MCRFile control needs a top"; return failure(); }
  SmallVector<std::string> banks;
  for (auto p : top.getPorts())
    if (p.name.getValue().starts_with("nicBridge") && p.name.getValue().ends_with("_mcr"))
      banks.push_back(p.name.str());
  auto bindings = top->getAttrOfType<ArrayAttr>("goldengate.nicMMIOBindings");
  if (banks.empty() || (bindings && bindings.size() != banks.size()) ||
      (banks.size() > 1 && !bindings)) {
    error = "NIC MCRFile control needs every indexed decoded bank binding";
    return failure();
  }
  struct Plan { std::string bank, control, adapter, wrapper; };
  SmallVector<Plan> plans;
  for (unsigned i = 0; i < banks.size(); ++i) {
    auto portPrefix = banks.size() == 1 ? std::string("nicBridge") : "nicBridge_" + std::to_string(i);
    if (banks[i] != portPrefix + "_mcr") {
      error = "NIC decoded banks must retain contiguous constructor order";
      return failure();
    }
    if (bindings) {
      auto row = dyn_cast<DictionaryAttr>(bindings[i]);
      auto widget = row ? row.getAs<IntegerAttr>("widget") : IntegerAttr();
      if (!widget || widget.getInt() != i || row.getAs<StringAttr>("mcr") != banks[i]) {
        error = "NIC decoded bank bindings differ from live ports";
        return failure();
      }
    }
    plans.push_back({banks[i], portPrefix + "_ctrl",
        "GGNICMCRFile" + (i ? "_" + std::to_string(i) : ""),
        "GGNICBridgeControlWrapper" + (i + 1 == banks.size() ? "" : "_" + std::to_string(i))});
  }
  // Check all banks against the unchanged boundary before wrapping any bank.
  // Every wrapper forwards the remaining banks with their original types.
  for (auto &p : plans)
    if (failed(mapBridgeControl(circuit, addressBits, idBits,
            static_cast<unsigned>(registry.registerCount), "", p.wrapper,
            p.adapter, p.bank, p.control, error, {}, top, true))) return failure();
  for (auto &p : plans) {
    auto input = circuit.getName().str();
    if (failed(mapBridgeControl(circuit, addressBits, idBits,
            static_cast<unsigned>(registry.registerCount), input, p.wrapper,
            p.adapter, p.bank, p.control, error))) return failure();
  }
  return success();
}

LogicalResult goldengate::mapClockBridgeControl(CircuitOp circuit,
    unsigned addressBits, unsigned idBits, std::string &error) {
  return mapBridgeControl(circuit, addressBits, idBits, 6,
      "GGClockBridgeWrapper", "GGClockBridgeControlWrapper",
      "GGClockBridgeMCRFile", "clockBridge_mcr", "clockBridge_ctrl", error);
}

LogicalResult goldengate::mapResetPulseBridgeControl(CircuitOp circuit,
    unsigned addressBits, unsigned idBits, std::string &error) {
  return mapBridgeControl(circuit, addressBits, idBits, 2,
      "GGResetPulseBridgeWrapper", "GGResetPulseBridgeControlWrapper",
      "GGResetPulseBridgeMCRFile", "resetBridge_mcr", "resetBridge_ctrl", error);
}

LogicalResult goldengate::mapUARTBridgeControl(CircuitOp circuit,
    unsigned addressBits, unsigned idBits, std::string &error) {
  unsigned count;
  if (failed(getUARTBridgeCount(circuit, count, error))) return failure();
  FModuleOp top;
  for (auto m : circuit.getOps<FModuleOp>()) if (m.getName() == circuit.getName()) top = m;
  if (!count || !top || circuit.getName() != "GGUARTMMIOWrapper") {
    error = "UART MCRFile control needs the active decoded UART wrapper"; return failure();
  }
  struct Plan { std::string bank, control, adapter, wrapper; };
  SmallVector<Plan> plans;
  for (unsigned i = 0; i < count; ++i)
    plans.push_back({indexedUARTName("uartBridge_mcr", i), indexedUARTName("uartBridge_ctrl", i),
        indexedUARTName("GGUARTMCRFile", i),
        i + 1 == count ? std::string("GGUARTBridgeControlWrapper") : "GGUARTBridgeControlWrapper_" + std::to_string(i)});
  for (auto &p : plans)
    if (failed(mapBridgeControl(circuit, addressBits, idBits, 6,
        "", p.wrapper, p.adapter, p.bank, p.control, error, {}, top, true))) return failure();
  for (auto &p : plans) {
    auto input = circuit.getName().str();
    if (failed(mapBridgeControl(circuit, addressBits, idBits, 6,
        input, p.wrapper, p.adapter, p.bank, p.control, error))) return failure();
  }
  return success();
}

LogicalResult goldengate::mapGroundTestBridgeControl(CircuitOp circuit,
    unsigned addressBits, unsigned idBits, std::string &error) {
  return mapBridgeControl(circuit, addressBits, idBits, 1,
      "GGGroundTestBridgeWrapper", "GGGroundTestBridgeControlWrapper",
      "GGGroundTestMCRFile", "groundTestBridge_mcr", "groundTestBridge_ctrl", error);
}

LogicalResult goldengate::mapPeekPokeBridgeControl(CircuitOp circuit,
    unsigned addressBits, unsigned idBits, std::string &error) {
  unsigned words = 7;
  FModuleOp bank, engine, queue;
  for (auto module : circuit.getOps<FModuleOp>()) {
    if (module.getName() == "GGPeekPokeMMIOBank") bank = module;
    if (module.getName() == "GGPeekPokeCycleEngine") engine = module;
    if (module.getName() == "GGPeekPokeStepQueue") queue = module;
  }
  if (bank && bank->hasAttr("goldengate.peekPokeMultiPort")) {
    detail::PeekPokeLayout layout;
    if (failed(detail::validateMultiPortPeekPoke(circuit, engine, bank, queue, layout, error))) return failure();
    words = layout.words;
  }
  return mapBridgeControl(circuit, addressBits, idBits, words,
      "GGPeekPokeMMIOWrapper", "GGPeekPokeBridgeControlWrapper",
      "GGPeekPokeMCRFile", "peekPokeBridge_mcr", "peekPokeBridge_ctrl", error);
}

LogicalResult goldengate::mapTracerVBridgeControl(CircuitOp circuit,
    unsigned addressBits, unsigned idBits, std::string &error) {
  // Required input invariants: active, uninstantiated trigger wrapper; one
  // contiguous decoded port per ordered TracerV bank, as produced by
  // addTracerVTriggerConfig. Each slave has independent AW/W/AR and response
  // state, matching one Widget.genCRFile instance per Scala bridge.
  // Annotations consumed/produced: none. Copied port targets transfer through
  // each wrapper; internal model/channel/clock identities remain unchanged.
  // IR mutations: add one MCRFile and wrapper per bank. All names, widths,
  // directions, host controls and consumed targets are checked before mutation.
  // Analyses required/preserved: none; hierarchy analyses must be rebuilt.
  // Output invariants: every decoded bank has its own local Nasti slave;
  // global allocation, arbitration and CPU stream storage remain later stages.
  if (circuit.getName() != "GGTracerVTriggerWrapper") {
    error = "TracerV MCRFile control needs the active trigger wrapper";
    return failure();
  }
  FModuleOp top;
  for (auto m : circuit.getOps<FModuleOp>())
    if (m.getName() == circuit.getName()) top = m;
  if (!top) {
    error = "TracerV MCRFile control requires a top module";
    return failure();
  }
  SmallVector<std::string> banks;
  for (auto p : top.getPorts())
    if (p.name.getValue().starts_with("tracerv_mcr"))
      banks.push_back(p.name.str());
  if (banks.empty()) {
    error = "TracerV MCRFile control requires decoded banks";
    return failure();
  }
  struct Plan { std::string bank, control, adapter, wrapper; };
  SmallVector<Plan> plans;
  for (unsigned i = 0; i < banks.size(); ++i) {
    std::string suffix = i ? "_" + std::to_string(i) : "";
    if (banks[i] != "tracerv_mcr" + suffix) {
      error = "TracerV decoded banks must retain contiguous bridge order";
      return failure();
    }
    plans.push_back({banks[i], "tracerv_ctrl" + suffix,
        "GGTracerVMCRFile" + suffix,
        "GGTracerVBridgeControlWrapper" +
            (i + 1 == banks.size() ? "" : "_" + std::to_string(i))});
  }
  // Preflight every bank against the original boundary. A malformed last bank
  // must not leave earlier banks partially mapped. Wrapping a bank preserves
  // all other ports and their types, so these checks remain true at each step.
  for (auto &p : plans)
    if (failed(mapBridgeControl(circuit, addressBits, idBits, 15,
            "", p.wrapper, p.adapter, p.bank, p.control, error, {}, top, true)))
      return failure();
  for (auto &p : plans) {
    std::string input = circuit.getName().str();
    if (failed(mapBridgeControl(circuit, addressBits, idBits, 15,
            input, p.wrapper, p.adapter, p.bank, p.control, error)))
      return failure();
  }
  return success();
}

LogicalResult goldengate::mapCPUStreamControl(CircuitOp circuit,
    unsigned addressBits, unsigned idBits, std::string &error) {
  // The stream allocator supplies an ordered occupancy bank. Infer its word
  // count from the actual FIRRTL interface; mapBridgeControl validates the
  // complete read/write token types before constructing the AXI MCRFile.
  unsigned bankWords = 0;
  for (auto top : circuit.getOps<FModuleOp>())
    if (top.getName() == circuit.getName())
      for (auto port : top.getPorts()) if (port.name == "cpuStream_mcr") {
        auto bundle = dyn_cast<BundleType>(port.type);
        auto read = bundle ? bundle.getElement("read") : std::nullopt;
        auto words = read ? dyn_cast<FVectorType>(read->type) : FVectorType();
        if (words) bankWords = words.getNumElements();
      }
  if (!bankWords) {
    error = "CPU stream control requires a nonempty occupancy bank";
    return failure();
  }
  return mapBridgeControl(circuit, addressBits, idBits, bankWords,
      "GGCPUStreamCountWrapper", "GGCPUStreamControlWrapper",
      "GGCPUStreamMCRFile", "cpuStream_mcr", "cpuStream_ctrl", error);
}

LogicalResult goldengate::attachCPUStreamControl(CircuitOp circuit,
    StringRef expectedTop, StringRef wrapperName, unsigned addressBits,
    unsigned idBits, std::string &error) {
  if (expectedTop.empty() || wrapperName.empty()) {
    error = "CPU stream control requires explicit nonempty wrapper identities";
    return failure();
  }
  ControlMMIOWidget registry;
  if (failed(deriveControlMMIOWidget(circuit, "CPUManagedStreamEngine_0",
      "GGCPUStreamCountBank", {"GGCPUStreamCountBank"}, registry, error,
      Direction::Out))) return failure();
  if (registry.registerCount > std::numeric_limits<unsigned>::max()) {
    error = "CPU stream control registry exceeds representable MCR lanes";
    return failure();
  }
  return mapBridgeControl(circuit, addressBits, idBits,
      static_cast<unsigned>(registry.registerCount), expectedTop, wrapperName,
      "GGCPUStreamMCRFile", "cpuStream_mcr", "cpuStream_ctrl", error);
}

// All preflight checks precede IR creation. Reject references to consumed
// decoded fields rather than attempting an ambiguous bank-to-AXI rename.
LogicalResult goldengate::mapLoadMemControl(CircuitOp circuit,
    unsigned addressBits, unsigned idBits, std::string &error) {
  const unsigned write[]{0,1,2,3,5}, data[]{4}, read[]{6,7}, readData[]{8};
  const DecodedBankGroup groups[]{{"loadmemWrite_mcr",write},{"loadmemData_mcr",data},
      {"loadmemRead_mcr",read},{"loadmemReadData_mcr",readData}};
  return mapBridgeControl(circuit,addressBits,idBits,9,
      "GGLoadMemReadDataWrapper","GGLoadMemControlWrapper","GGLoadMemMCRFile",
      "","loadmem_ctrl",error,groups);
}

LogicalResult goldengate::mapSimulationMasterControl(CircuitOp circuit,
    unsigned addressBits, unsigned idBits, std::string &error) {
  return mapBridgeControl(circuit, addressBits, idBits, 3,
      "GGSimulationMasterWrapper", "GGSimulationMasterControlWrapper",
      "GGSimulationMasterMCRFile", "simulationMaster_mcr", "simulationMaster_ctrl", error);
}

// Requires: uninstantiated GGTSIMMIOWrapper, a validated MMIO registry
// with matching bank/wrapper UInt32 lanes, host clock/reset and annotations.
// Consumes: decoded tsiBridge_mcr port, with references rejected before mutation.
// Produces: no annotation classes; copied targets transfer, inner targets stay.
// Mutates: adds a FIRRTL MCRFile and wrapper, replacing decoded lanes with Nasti.
// Preserves: inner modules, TSI register state, channel/clock/constructor metadata.
// Output: independent AW/W capture, held B/R responses and registry-derived
// local decode. Invalid reads alias lane zero without a lane read handshake;
// invalid writes cannot commit.
// The platform control slave binding remains a separate transformation.
LogicalResult goldengate::mapTSIBridgeControl(CircuitOp circuit,
    unsigned addressBits, unsigned idBits, std::string &error) {
  unsigned count;if(failed(getTSIBridgeCount(circuit,count,error)))return failure();
  if(!count){error="TSI control requires an enabled bridge";return failure();}
  if(circuit.getName()!="GGTSIMMIOWrapper"){error="TSI control requires its MMIO wrapper";return failure();}
  FModuleOp top;for(auto m:circuit.getOps<FModuleOp>())if(m.getName()==circuit.getName())top=m;
  struct Plan {std::string bank,control,adapter,wrapper;unsigned words;};SmallVector<Plan> plans;
  for(unsigned i=0;i<count;++i) {
    auto bank=indexedTSIName("GGTSIMMIOBank",i);ControlMMIOWidget registry;
    auto widget=StringAttr::get(circuit.getContext(),"TSIBridgeModule_"+std::to_string(i));
    if(failed(deriveControlMMIOWidget(circuit,widget.getValue(),bank,{bank},registry,error,Direction::Out)))return failure();
    if(registry.registerCount>std::numeric_limits<unsigned>::max()) {error="TSI register count exceeds the supported MCR lane count";return failure();}
    plans.push_back({indexedTSIName("tsiBridge_mcr",i),indexedTSIName("tsiBridge_ctrl",i),
      indexedTSIName("GGTSIMCRFile",i),i+1==count?std::string("GGTSIBridgeControlWrapper"):"GGTSIBridgeControlWrapper_"+std::to_string(i),unsigned(registry.registerCount)});
  }
  for(auto &p:plans)if(failed(mapBridgeControl(circuit,addressBits,idBits,p.words,"",p.wrapper,p.adapter,p.bank,p.control,error,{},top,true)))return failure();
  for(auto &p:plans)if(failed(mapBridgeControl(circuit,addressBits,idBits,p.words,circuit.getName(),p.wrapper,p.adapter,p.bank,p.control,error)))return failure();
  return success();
}

LogicalResult goldengate::mapCTCBridgeControl(CircuitOp circuit,
    unsigned addressBits, unsigned idBits, std::string &error) {
  ControlMMIOWidget registry;
  if (failed(deriveControlMMIOWidget(circuit, "CTCBridgeModule_0",
          "GGCTCMMIOBank", {"GGCTCMMIOBank"}, registry, error, Direction::Out)))
    return failure();
  if (registry.registerCount != 1) {
    error = "CTC requires its one-word done register";
    return failure();
  }
  return mapBridgeControl(circuit, addressBits, idBits, 1, circuit.getName(),
      "GGCTCBridgeControlWrapper", "GGCTCMCRFile", "ctc_mcr", "ctc_ctrl", error);
}

// Requires: uninstantiated GGBlockDevMMIOWrapper, a validated MMIO registry
// with matching bank/wrapper UInt32 lanes, host clock/reset and annotations.
// Consumes: blockdevBridge_mcr; references to its fields are rejected atomically.
// Produces: no annotation classes; copied port targets transfer to the wrapper.
// Mutates: adds FIRRTL MCRFile hardware and replaces the decoded bank with Nasti.
// Preserves: inner modules, bank state and channel/clock/constructor metadata.
// Output: independent AW/W capture, held response flags/IDs, live selected R
// data and registry-derived local decode. Invalid indices read lane zero
// without a lane read handshake and cannot commit writes.
// Platform slave binding and BlockDev timing remain separate transformations.
LogicalResult goldengate::mapBlockDevBridgeControl(CircuitOp circuit,
    unsigned addressBits, unsigned idBits, std::string &error, unsigned index) {
  ControlMMIOWidget registry;
  auto bankName = blockDevBankName(index);
  const llvm::StringRef modules[]{bankName};
  if (failed(deriveControlMMIOWidget(circuit, "BlockDevBridgeModule_" + std::to_string(index),
          modules[0], modules, registry, error, Direction::Out)))
    return failure();
  if (registry.registerCount > std::numeric_limits<unsigned>::max()) {
    error = "BlockDev register count exceeds the supported MCR lane count";
    return failure();
  }
  // Widget.genCRFile sizes MCRFile from crRegistry.numRegs. Check the bank's
  // registry and typed lanes first; the shared transport also checks the
  // wrapper's bank type before any operation or annotation is changed.
  return mapBridgeControl(circuit, addressBits, idBits,
      static_cast<unsigned>(registry.registerCount),
      "GGBlockDevMMIOWrapper", "GGBlockDevBridgeControlWrapper",
      "GGBlockDevMCRFile", "blockdevBridge_mcr", "blockdevBridge_ctrl", error);
}

// Requires: active uninstantiated GGFASEDMMIOWrapper, a validated register
// registry and exactly matching UInt32 MCR lanes, host clock/reset and annotations.
// Consumes: fasedBridge_mcr; unexpected decoded references reject atomically.
// Produces: no annotation classes. Copied port targets transfer to the new top;
// internal clock/model/channel and constructor identities remain on inner ops.
// Mutates: adds ordinary FIRRTL MCRFile state and a Nasti-to-bank wrapper.
// Preserves: FASED register permissions, timing state, histograms and MMIO order.
// Output: independent AW/W capture, held B/R flags/IDs, live R data and registry-
// derived local decode. Out-of-range indices read lane zero and cannot write. Host
// reset clears flags only; the legacy zero MCR strobe and burst checks remain.
// Platform control slave binding and simulator emission are separate steps.
LogicalResult goldengate::mapFASEDBridgeControl(CircuitOp circuit,
    unsigned addressBits,unsigned idBits,std::string &error) {
 return runFASEDModelStage(circuit,error,[&](CircuitOp c,unsigned index,unsigned count,bool selected,bool validateOnly,std::string &e){
  FASEDModelStage stage(index,count,selected,validateOnly,"FASEDMMIOWrapper","FASEDBridgeControlWrapper");
  if(!stage.accepts(c)){e="FASED MCRFile needs the active MMIO wrapper";return failure();}
  auto source=stage.modelWrapper("FASEDMMIOWrapper");ControlMMIOWidget registry;
  const llvm::StringRef modules[]{source};
  if(failed(deriveControlMMIORegistry(c,"FASEDMemoryTimingModel_"+std::to_string(index),modules,registry,e)))return failure();
  if(registry.registerCount>std::numeric_limits<unsigned>::max()){e="FASED register count exceeds supported MCR lane count";return failure();}
  return mapBridgeControl(c,addressBits,idBits,static_cast<unsigned>(registry.registerCount),c.getName(),stage.wrapper,
      stage.name("GGFASEDMCRFile"),stage.name("fasedBridge_mcr"),stage.name("fasedBridge_ctrl"),e,{},FModuleOp(),validateOnly);
 },true);
}

// Requires: freshly materialized PrintBridge configuration banks and retained
// constructors. Consume decoded MCR interfaces on new wrappers only. Preserve
// the target circuit, bank modules, annotations and target/reset identities.
// Generate the shared Lib.scala MCRFile operations, not a second AXI engine.
// Global widget allocation, stream adaptation and FAME binding remain pending.
LogicalResult goldengate::materializePrintBridgeAXIControls(CircuitOp circuit,
    ArrayRef<FModuleOp> configs, unsigned addressBits, unsigned idBits,
    llvm::SmallVectorImpl<FModuleOp> &modules, std::string &error) {
  auto reject = [&](StringRef why) { error = why.str(); return failure(); };
  llvm::StringSet<> names;
  std::set<std::pair<std::string, std::string>> identities;
  for (auto &op : circuit.getBodyBlock()->getOperations()) {
    if (auto m = dyn_cast<FModuleLike>(&op)) names.insert(m.getModuleName());
    if (auto prior = op.getAttrOfType<DictionaryAttr>("goldengate.printAXI")) {
      auto target = prior.getAs<StringAttr>("bridgeTarget");
      auto reset = prior.getAs<StringAttr>("resetPortName");
      if (target && reset) identities.emplace(target.getValue().str(), reset.getValue().str());
    }
  }
  auto unique = [&](StringRef base) {
    std::string name = base.str();
    for (unsigned suffix = 1; names.count(name); ++suffix)
      name = base.str() + "_" + std::to_string(suffix);
    names.insert(name); return name;
  };
  SmallVector<std::pair<std::string, std::string>> allocated;
  // Preflight every bank before creating either an adapter or a wrapper.
  if (addressBits < 5 || !idBits)
    return reject("PrintBridge MCRFile needs at least five address bits and nonzero IDs");
  for (auto config : configs) {
    if (!config || config->getParentOp() != circuit || config.getNumPorts() != 12)
      return reject("PrintBridge AXI requires configuration banks in this circuit");
    auto layout = config->getAttrOfType<DictionaryAttr>("goldengate.printConfig");
    auto target = layout ? layout.getAs<StringAttr>("bridgeTarget") : StringAttr();
    auto reset = layout ? layout.getAs<StringAttr>("resetPortName") : StringAttr();
    auto bits = layout ? layout.getAs<IntegerAttr>("tokenBits") : IntegerAttr();
    auto cycles = layout ? layout.getAs<IntegerAttr>("cycleBits") : IntegerAttr();
    auto inclusive = layout ? layout.getAs<BoolAttr>("roiInclusive") : BoolAttr();
    auto pulse = layout ? layout.getAs<IntegerAttr>("flushPulseLength") : IntegerAttr();
    if (!target || !reset || target.getValue().empty() || reset.getValue().empty() ||
        !bits || bits.getInt() < 8 || bits.getInt() > (1LL << 30) ||
        (bits.getInt() & (bits.getInt()-1)) || !cycles || cycles.getInt() != 64 ||
        !inclusive || !inclusive.getValue() || !pulse ||
        pulse.getInt() != (bits.getInt() < 512 ? 512 / bits.getInt() : 1))
      return reject("PrintBridge AXI has incompatible config metadata");
    if (!identities.emplace(target.getValue().str(), reset.getValue().str()).second)
      return reject("PrintBridge AXI target/reset identity already materialized or duplicated");
    const char *ports[] = {"hostClock", "hostReset", "hValid", "bufferReady", "hBits",
        "hReady", "fromHostValid", "tokenValid", "tokenData", "currentCycle", "enable", "mcr"};
    for (unsigned p = 0; p < 11; ++p) {
      Type expected = p == 0 ? Type(ClockType::get(circuit.getContext())) :
          p == 4 ? config.getPortType(p) : Type(UIntType::get(circuit.getContext(),
              p == 8 ? bits.getInt() : p == 9 ? 64 : 1));
      if (config.getPortName(p) != ports[p] || config.getPortType(p) != expected ||
          config.getPortDirection(p) != (p < 5 ? Direction::In : Direction::Out) ||
          (p == 4 && (!isa<BundleType>(expected) || !cast<FIRRTLBaseType>(expected).isPassive())))
        return reject("PrintBridge AXI config interface mismatch");
    }

    auto wrapper = unique("GGPrintBridgeAXI"), adapter = unique("GGPrintBridgeMCRFile");
    if (failed(mapBridgeControl(circuit, addressBits, idBits, 6, "", wrapper,
          adapter, "mcr", "ctrl", error, {}, config, true))) return failure();
    allocated.emplace_back(wrapper, adapter);
  }
  OpBuilder b(circuit.getContext());
  for (unsigned i = 0; i < configs.size(); ++i) {
    auto config = configs[i];
    FModuleOp wrapper;
    auto &names = allocated[i];
    if (failed(mapBridgeControl(circuit, addressBits, idBits, 6, "", names.first,
          names.second, "mcr", "ctrl", error, {}, config, false, &wrapper)))
      return failure(); // All rejection conditions were checked above.
    NamedAttrList metadata(config->getAttrOfType<DictionaryAttr>("goldengate.printConfig"));
    metadata.set("configModule", b.getStringAttr(config.getName()));
    metadata.set("mcrModule", b.getStringAttr(names.second));
    metadata.set("addressBits", b.getI64IntegerAttr(addressBits));
    metadata.set("idBits", b.getI64IntegerAttr(idBits));
    wrapper->setAttr("goldengate.printAXI", metadata.getDictionary(circuit.getContext()));
    modules.push_back(wrapper);
  }
  return success();
}

// The composed print bank uses the same transport as the standalone ROI bank.
LogicalResult goldengate::materializePrintBridgeStreamAXI(CircuitOp circuit,
    FModuleOp config, unsigned addressBits, unsigned idBits,
    StringRef wrapperName, StringRef adapterName, FModuleOp &host,
    std::string &error) {
  return mapBridgeControl(circuit, addressBits, idBits, 6, "", wrapperName,
      adapterName, "mcr", "ctrl", error, {}, config, false, &host);
}

LogicalResult goldengate::materializeAutoCounterBridgeAXI(CircuitOp circuit,
    FModuleOp bank, unsigned addressBits, unsigned idBits,
    StringRef wrapperName, StringRef adapterName, FModuleOp &host,
    std::string &error) {
  auto rows = bank ? bank->getAttrOfType<ArrayAttr>("goldengate.mmioRegisters")
                   : ArrayAttr();
  if (!rows || rows.empty() || rows.size() > std::numeric_limits<unsigned>::max()) {
    error = "AutoCounter AXI requires a nonempty decoded register catalog";
    return failure();
  }
  return mapBridgeControl(circuit, addressBits, idBits, rows.size(), "",
      wrapperName, adapterName, "mcr", "ctrl", error, {}, bank, false, &host);
}

LogicalResult goldengate::materializeRegisterBankAXI(CircuitOp circuit,
    FModuleOp bank, unsigned addressBits, unsigned idBits,
    StringRef wrapperName, StringRef adapterName, FModuleOp &host,
    std::string &error) {
  auto rows = bank ? bank->getAttrOfType<ArrayAttr>("goldengate.mmioRegisters")
                   : ArrayAttr();
  if (!rows || rows.empty() || rows.size() > std::numeric_limits<unsigned>::max()) {
    error = "Register bank AXI needs a nonempty decoded register catalog";
    return failure();
  }
  return mapBridgeControl(circuit, addressBits, idBits, rows.size(), "",
      wrapperName, adapterName, "mcr", "ctrl", error, {}, bank, false, &host);
}
