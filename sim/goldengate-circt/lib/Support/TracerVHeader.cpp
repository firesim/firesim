// See LICENSE for license details.
// Oracle: TracerVBridgeModule.genHeader, RationalClock.toC, Widget.genConstructor.
// Required input invariants: live Rocket trigger bank/token engine, 6144-beat
// stream queue, ordered CPU transport and allocated host control graph.
// Annotations consumed: none; reads BridgeIO, ChannelClockInfo and OutputFile.
// Annotations produced: extends the sole .const.h OutputFile with driver ABI.
// IR mutations: only retained output annotation body and completion marker.
// Analyses required: InstanceGraph and resolved bridge target identity.
// Analyses preserved: all hardware, channel, clock and hierarchy semantics.
// Output invariants: one checked constructor per live engine; all rejection
// precedes the single annotation mutation, including failures in later records.
#include "goldengate/TracerVHeader.h"
#include "goldengate/PlatformGeometry.h"
#include "goldengate/TracerVConfig.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/BridgeClockInfo.h"
#include "goldengate/CPUStreamRead.h"
#include "circt/Dialect/FIRRTL/FIRRTLInstanceGraph.h"
#include "mlir/IR/Builders.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/APSInt.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/Support/raw_ostream.h"
#include <functional>
#include <cstdint>

using namespace mlir;
using namespace circt::firrtl;
LogicalResult goldengate::prepareTracerVHeader(
    CircuitOp circuit, std::string &error) {
  unsigned cpuDataBits;
  if (failed(getCPUManagedDataBits(circuit, cpuDataBits, error))) return failure();
  auto reject = [&](StringRef why) { error = why.str(); return failure(); };
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!raw) return reject("TracerVBridge header needs retained annotations");
  DictionaryAttr output;
  unsigned outputIndex = 0;
  for (auto [i, attr] : llvm::enumerate(raw)) {
    auto d = dyn_cast<DictionaryAttr>(attr);
    auto cls = d ? d.getAs<StringAttr>("class") : StringAttr();
    if (!cls) return reject("malformed TracerVBridge header annotation");
    auto suffix = d.getAs<StringAttr>("fileSuffix");
    if (cls.getValue() == AnnotationClasses::OutputFile && suffix && suffix == ".const.h") {
      if (output) return reject("ambiguous driver header output");
      output = d; outputIndex = i;
    }
  }
  auto previous = output ? output.getAs<StringAttr>("body") : StringAttr();
  if (!previous || output.get("goldengate.tracervHeader"))
    return reject("TracerVBridge needs one driver header without a prior TracerV constructor");

  circt::firrtl::InstanceGraph graph(circuit);
  auto *top = graph.lookup(StringAttr::get(circuit.getContext(), circuit.getName()));
  if (!top || !top->noUses()) return reject("invalid TracerVBridge header top");
  auto liveModule = [&](StringRef name) -> FModuleOp {
    auto *target = graph.lookup(StringAttr::get(circuit.getContext(), name));
    if (!target) return {};
    // Count instance paths, saturating at two, without expanding shared target
    // hierarchy. A module definition alone cannot authorize a constructor.
    llvm::DenseMap<circt::igraph::InstanceGraphNode *, unsigned> counts;
    llvm::DenseSet<circt::igraph::InstanceGraphNode *> active;
    bool recursive = false;
    std::function<unsigned(circt::igraph::InstanceGraphNode *)> count = [&](auto *node) {
      if (active.count(node)) { recursive = true; return 0U; }
      auto found = counts.find(node);
      if (found != counts.end()) return found->second;
      active.insert(node);
      unsigned n = node == target;
      for (auto *record : *node) n = std::min(2U, n + count(record->getTarget()));
      active.erase(node); counts[node] = n; return n;
    };
    if (count(top) != 1 || recursive) return {};
    return dyn_cast<FModuleOp>(target->getModule().getOperation());
  };
  auto decoder = liveModule("GGControlAddressDecode");
  auto writes = liveModule("GGControlWidgetWriteWrapper");
  auto reads = liveModule("GGControlReadDispatchWrapper");
  if (!decoder || !writes || !reads)
    return reject("TracerVBridge bank, decoder and read/write bindings need unique live instance paths");
  struct Plan {
    DictionaryAttr bridge;
    FModuleOp engine;
    unsigned ordinal;
  };
  SmallVector<Plan> plans;
  llvm::DenseSet<Operation *> engines;
  for (auto attr : raw) {
    auto bridge = cast<DictionaryAttr>(attr);
    if (bridge.getAs<StringAttr>("class") != AnnotationClasses::BridgeIO ||
        bridge.getAs<StringAttr>("widgetClass") != "firechip.goldengateimplementations.TracerVBridgeModule")
      continue;
    auto resolved = resolveBridgeClockInfo(circuit, bridge, error);
    if (!resolved) return failure();
    auto engine = dyn_cast<FModuleOp>(resolved->module.getOperation());
    unsigned ordinal = 0;
    StringRef tail = engine ? engine.getName() : StringRef();
    if (!engine || resolved->port != 2 || resolved->fieldID != 0 ||
        !tail.consume_front("GGTracerVTokenEngine") ||
        (!tail.empty() && (!tail.consume_front("_") || tail.empty() ||
                           tail.getAsInteger(10, ordinal) || !ordinal)) ||
        engine.getName() != "GGTracerVTokenEngine" +
            (ordinal ? "_" + std::to_string(ordinal) : "") ||
        liveModule(engine.getName()) != engine || !engines.insert(engine).second)
      return reject("TracerV driver needs distinct uniquely live native engine HostPorts");
    plans.push_back({bridge, engine, ordinal});
  }
  if (plans.empty()) return reject("TracerV header needs a live bridge constructor");
  llvm::sort(plans, [](const Plan &a, const Plan &b) { return a.ordinal < b.ordinal; });
  // Construction ordinals select native bank/queue/port contracts. Widget
  // numbers and shared CPU stream indices are resolved independently below.
  for (auto [i, plan] : llvm::enumerate(plans))
    if (plan.ordinal != i) return reject("TracerV engine ordinals are not contiguous");
  for (auto pair : {std::make_pair(writes, "goldengate.controlWriteBindings"),
                    std::make_pair(reads, "goldengate.controlReadBindings")}) {
    auto bindings = pair.first->getAttrOfType<ArrayAttr>(pair.second);
    unsigned count = 0;
    if (bindings) for (auto attr : bindings) {
      auto row = dyn_cast<DictionaryAttr>(attr);
      auto port = row ? row.getAs<StringAttr>("port") : StringAttr();
      if (port && (port == "tracerv_ctrl" || port.getValue().starts_with("tracerv_ctrl_"))) ++count;
    }
    if (count != plans.size()) return reject("TracerV control bindings do not cover the live constructors");
  }
  std::string snippet;
  llvm::raw_string_ostream out(snippet);
  llvm::DenseSet<unsigned> widgetIndices, streamIndices;
  for (auto plan : plans) {
    auto bridge = plan.bridge;
    auto engine = plan.engine;
    std::string suffix = plan.ordinal ? "_" + std::to_string(plan.ordinal) : "";
    auto bank = liveModule("GGTracerVTriggerConfig" + suffix);
    auto queue = liveModule("GGTracerVStreamQueue6144" + suffix);
    if (!bank || !queue) return reject("TracerV constructor needs its uniquely live trigger bank and queue");
    std::string controlPort = "tracerv_ctrl" + suffix;
    std::string sourcePort = "tracerv_stream" + suffix;
    auto findBinding = [&](FModuleOp module, StringRef attribute) -> DictionaryAttr {
      auto bindings = module->getAttrOfType<ArrayAttr>(attribute);
      DictionaryAttr found;
      if (!bindings) return {};
      for (auto attr : bindings) {
        auto d = dyn_cast<DictionaryAttr>(attr);
        auto port = d ? d.getAs<StringAttr>("port") : StringAttr();
        if (!port || port != controlPort) continue;
        if (found) return {};
        found = d;
      }
      return found;
    };
    auto binding = findBinding(writes, "goldengate.controlWriteBindings");
    if (!binding || binding != findBinding(reads, "goldengate.controlReadBindings"))
      return reject("TracerVBridge read and write control identities differ");
    auto slave = binding.getAs<IntegerAttr>("slave");
    auto regions = decoder->getAttrOfType<ArrayAttr>("goldengate.controlRegions");
    if (!slave || slave.getInt() < 0 || !regions || uint64_t(slave.getInt()) >= regions.size())
      return reject("missing TracerVBridge control allocation");
    auto row = dyn_cast<DictionaryAttr>(regions[slave.getInt()]);
    auto name = row ? row.getAs<StringAttr>("name") : StringAttr();
    auto regionSlave = row ? row.getAs<IntegerAttr>("slave") : IntegerAttr();
    auto start = row ? row.getAs<IntegerAttr>("start") : IntegerAttr();
    auto size = row ? row.getAs<IntegerAttr>("size") : IntegerAttr();
    unsigned widgetIndex = 0;
    StringRef identity = name ? name.getValue() : StringRef();
    if (name != binding.getAs<StringAttr>("name") || !identity.consume_front("TracerVBridgeModule_") || identity.empty() ||
        identity.getAsInteger(10, widgetIndex) || !regionSlave || regionSlave.getInt() != slave.getInt() ||
        !start || start.getInt() < 0 || start.getInt() % 4 || !size || size.getInt() < 60)
      return reject("invalid TracerVBridge widget identity or MMIO region");
    auto address = decoder.getNumPorts() ? dyn_cast<UIntType>(decoder.getPortType(0)) : UIntType();
    if (!address || !address.getWidth() || *address.getWidth() < 1 || *address.getWidth() > 63 ||
        uint64_t(start.getInt()) >= (uint64_t(1) << *address.getWidth()) ||
        uint64_t(size.getInt()) > (uint64_t(1) << *address.getWidth()) - start.getInt())
      return reject("TracerVBridge MMIO region exceeds control address width");
    for (auto [i, attr] : llvm::enumerate(regions)) {
      if (i == uint64_t(slave.getInt())) continue;
      auto d = dyn_cast<DictionaryAttr>(attr);
      auto otherName = d ? d.getAs<StringAttr>("name") : StringAttr();
      auto otherStart = d ? d.getAs<IntegerAttr>("start") : IntegerAttr();
      auto otherSize = d ? d.getAs<IntegerAttr>("size") : IntegerAttr();
      if (!otherName || otherName == name || !otherStart || otherStart.getInt() < 0 ||
          !otherSize || otherSize.getInt() <= 0 ||
          uint64_t(otherStart.getInt()) >= (uint64_t(1) << *address.getWidth()) ||
          uint64_t(otherSize.getInt()) > (uint64_t(1) << *address.getWidth()) - otherStart.getInt() ||
          (uint64_t(otherStart.getInt()) < uint64_t(start.getInt()) + size.getInt() &&
           uint64_t(start.getInt()) < uint64_t(otherStart.getInt()) + otherSize.getInt()))
        return reject("ambiguous TracerVBridge MMIO allocation");
    }
    if (!widgetIndices.insert(widgetIndex).second)
      return reject("TracerV constructors share a widget identity");
    auto uint = [&](unsigned w) { return UIntType::get(circuit.getContext(), w, false); };
    auto fieldType = [](Type t, StringRef name) -> Type {
      auto bundle = dyn_cast_or_null<BundleType>(t);
      auto field = bundle ? bundle.getElement(name) : std::nullopt;
      return field ? field->type : Type();
    };
    auto transport = liveModule("GGCPUStreamRead");
    auto key = engine ? engine->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor") : DictionaryAttr();
    TracerVConfig config;
    if (!engine || !queue || !transport || !key || key != bank->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor") ||
        key.getAs<StringAttr>("class") != "firechip.bridgeinterfaces.TraceBundleWidths" ||
        !config.parse(key) || engine.getNumPorts() != 5 ||
        engine.getPortName(2) != "hPort" || engine.getPortName(4) != "stream" ||
        fieldType(fieldType(engine.getPortType(2),"hBits"),"tiletrace_trace_retiredinsns_0_iaddr") != uint(config.iaddrWidth) ||
        fieldType(engine.getPortType(4),"bits") != uint(512))
      return reject("TracerV header needs the live trace constructor and 512-bit stream");
    auto payload=dyn_cast_or_null<BundleType>(fieldType(engine.getPortType(2),"hBits"));
    if(!payload || payload.getNumElements()!=config.names.size())
      return reject("TracerV driver trace payload differs from constructor");
    for(unsigned i=0;i<config.names.size();++i) {
      auto f=payload.getElement(config.names[i]);
      if(!f || f->isFlip!=(i>=config.inputs()) || f->type!=uint(config.widths[i]))
        return reject("TracerV driver trace field differs from constructor");
    }
    auto clock = bridge ? bridge.getAs<DictionaryAttr>("clockInfo") : DictionaryAttr();
    auto clockName = clock ? clock.getAs<StringAttr>("name") : StringAttr();
    auto multiplier = clock ? clock.getAs<IntegerAttr>("multiplier") : IntegerAttr();
    auto divisor = clock ? clock.getAs<IntegerAttr>("divisor") : IntegerAttr();
    auto mapping = bridge ? bridge.getAs<DictionaryAttr>("channelMapping") : DictionaryAttr();
    if (!mapping || mapping.size() != config.names.size()) return reject("TracerV requires constructor-matched analyzed channels");
    for(auto &name:config.names)if(!mapping.getAs<StringAttr>(name))
      return reject("TracerV driver channel identities differ from constructor");
    if(bank.getNumPorts()!=5)return reject("TracerV driver requires the trigger bank interface");
    for(unsigned lane=0;lane<config.retireWidth;++lane)
      for(auto f:{std::pair<StringRef,unsigned>{"valid",1},{"iaddr",config.iaddrWidth},{"insn",config.insnWidth}})
        if(fieldType(bank.getPortType(2),TracerVConfig::observation(lane,f.first))!=uint(f.second))
          return reject("TracerV driver observation lane differs from constructor");
    auto resolved = resolveBridgeClockInfo(circuit, bridge, error);
    if (!resolved) return failure();
    if (bridge.getAs<DictionaryAttr>("widgetConstructorKey") != key ||
        resolved->module != engine || *resolved->port != 2 || resolved->fieldID != 0)
      return reject("TracerV driver needs a resolved engine HostPort and rational clock analysis");
    auto stream = queue->getAttrOfType<DictionaryAttr>("goldengate.streamParameters");
    auto index = stream ? stream.getAs<IntegerAttr>("index") : IntegerAttr();
    auto depth = stream ? stream.getAs<IntegerAttr>("depth") : IntegerAttr();
    auto bytes = stream ? stream.getAs<IntegerAttr>("widthBytes") : IntegerAttr();
    auto streamName = stream ? stream.getAs<StringAttr>("name") : StringAttr();
    auto space = transport->getAttrOfType<IntegerAttr>("goldengate.streamAddressSpaceBits");
    auto sources = transport->getAttrOfType<ArrayAttr>("goldengate.sourceStreams");
    // The queue's local index is independent of the shared CPU allocation:
    // SimpleNIC precedes TracerV in the NIC recipe, while Print queues follow it.
    // Resolve the driver index by identity, then check its actual transport port.
    if (!sources || sources.empty() || sources.size() > INT32_MAX / 4)
      return reject("TracerV requires an ordered CPU stream catalog");
    unsigned sourceCount = sources.size(), addressPort = sourceCount + 5;
    std::optional<unsigned> driverIndex;
    llvm::StringSet<> sourceNames, sourcePorts;
    for (auto [i, attr] : llvm::enumerate(sources)) {
      auto entry = dyn_cast<DictionaryAttr>(attr);
      auto name = entry ? entry.getAs<StringAttr>("name") : StringAttr();
      auto port = entry ? entry.getAs<StringAttr>("port") : StringAttr();
      auto slot = entry ? entry.getAs<IntegerAttr>("index") : IntegerAttr();
      auto capacity = entry ? entry.getAs<IntegerAttr>("depth") : IntegerAttr();
      auto width = entry ? entry.getAs<IntegerAttr>("widthBytes") : IntegerAttr();
      auto base = entry ? entry.getAs<IntegerAttr>("bufferBaseAddress") : IntegerAttr();
      if (!name || name.getValue().empty() || !port || port.getValue().empty() ||
          !sourceNames.insert(name.getValue()).second || !sourcePorts.insert(port.getValue()).second ||
          !slot || slot.getInt() != int64_t(i) || !capacity || capacity.getInt() <= 0 ||
          capacity.getInt() > (1 << 19) / 64 || !width || width.getInt() != 64 ||
          !base || base.getInt() != int64_t(i) * (1 << 19))
        return reject("TracerV CPU stream catalog has inconsistent identities or allocation");
      if (name == streamName || port == sourcePort) {
        if (driverIndex || name != streamName || port != sourcePort || capacity != depth || width != bytes)
          return reject("TracerV CPU stream identity or geometry differs from its queue");
        driverIndex = i;
      }
    }
    if (!driverIndex) return reject("TracerV is missing from the shared CPU stream catalog");
    unsigned streamPort = 2 + *driverIndex;
    if (!streamIndices.insert(*driverIndex).second)
      return reject("TracerV constructors share a CPU stream slot");
    if (!index || index.getInt() != plan.ordinal || !depth || depth.getInt() != 6144 || !bytes || bytes.getInt() != 64 ||
        !streamName || streamName.getValue() != "TRACERVBRIDGEMODULE_" + std::to_string(widgetIndex) + "_to_cpu_stream" ||
        !space || space.getInt() != 19 || queue.getNumPorts() != 5 ||
        fieldType(queue.getPortType(2),"bits") != uint(512) || fieldType(queue.getPortType(3),"bits") != uint(512) ||
        transport.getNumPorts() != sourceCount + 14 + unsigned(transport->hasAttr("goldengate.f2CPUWordReads")) ||
        transport.getPortName(streamPort) != (sourceCount == 1 ? "stream" : "stream_" + std::to_string(*driverIndex)) ||
        transport.getPortDirection(streamPort) != Direction::In ||
        fieldType(transport.getPortType(streamPort),"bits") != uint(512))
      return reject("TracerV stream index, name, capacity or CPU transport differs from its driver");
    if (transport.getPortName(addressPort) != "ar_bits_addr" || transport.getPortType(addressPort) != uint(64) ||
        transport.getPortDirection(addressPort) != Direction::In || transport.getPortType(sourceCount + 11) != uint(cpuDataBits))
      return reject("TracerV CPU stream address/data boundary differs");
    bool f2Words = transport->hasAttr("goldengate.f2CPUWordReads");
    if (f2Words && failed(validateF2CPUStreamWordReads(transport, error))) return failure();
    SmallVector<unsigned> grants(sourceCount, 0);
    for (auto eq : transport.getOps<EQPrimOp>()) {
      auto bits = eq.getLhs().getDefiningOp<BitsPrimOp>();
      if (!bits || bits.getInput() != transport.getBodyBlock()->getArgument(addressPort)) continue;
      auto selector = eq.getRhs().getDefiningOp<ConstantOp>();
      if (f2Words && selector && bits.getLo() == 0 &&
          bits.getHi() >= 1 && bits.getHi() <= 4 && selector.getValue() == 0)
        continue; // Exact native/normalized PCI alignment predicates were checked above.
      if (bits.getHi() != 63 || bits.getLo() != space.getInt() || !selector ||
          selector.getValue().getLimitedValue() >= sourceCount)
        return reject("TracerV CPU stream grant differs from the ordered allocation");
      ++grants[selector.getValue().getLimitedValue()];
    }
    if (llvm::any_of(grants, [](unsigned n) { return n != 1; }))
      return reject("TracerV CPU stream has missing or ambiguous address grants");
    unsigned memories = 0;
    for (auto mem : queue.getOps<MemOp>()) {
      if (mem.getDepth() != uint64_t(depth.getInt()) || mem.getDataType() != uint(512) ||
          mem.getReadLatency() != 0 || mem.getWriteLatency() != 1)
        return reject("TracerV stream capacity differs from its native memory");
      ++memories;
    }
    if (memories != 1) return reject("TracerV stream requires one live queue memory");
    auto registers = bank->getAttrOfType<ArrayAttr>("goldengate.mmioRegisters");
    if (!registers || registers.size() != 15 || bank.getNumPorts() != 5 || bank.getPortName(4) != "mcr" ||
        bank.getPortType(0) != ClockType::get(circuit.getContext()) || bank.getPortType(1) != uint(1) ||
        bank.getPortType(3) != engine.getPortType(3) ||
        fieldType(bank.getPortType(2),"valid") != uint(1) || fieldType(bank.getPortType(2),"iaddr") != uint(config.iaddrWidth) ||
        fieldType(bank.getPortType(2),"insn") != uint(config.insnWidth))
      return reject("TracerV driver requires the fifteen-word trigger MCR bank");
    for (unsigned i = 0; i < 5; ++i)
      if (bank.getPortDirection(i) != (i == 4 ? Direction::Out : Direction::In))
        return reject("TracerV MCR bank directions differ");
    for (StringRef group : {"read", "write"}) {
      auto slots = dyn_cast_or_null<FVectorType>(fieldType(bank.getPortType(4), group));
      if (!slots || slots.getNumElements() != 15 || fieldType(slots.getElementType(),"bits") != uint(32))
        return reject("TracerV MMIO addresses require fifteen 32-bit slots");
    }
    const char *words[]{"initDone", "traceEnable", "hostTriggerPCStartHigh", "hostTriggerPCStartLow",
        "hostTriggerPCEndHigh", "hostTriggerPCEndLow", "hostTriggerCycleCountStartHigh", "hostTriggerCycleCountStartLow",
        "hostTriggerCycleCountEndHigh", "hostTriggerCycleCountEndLow", "hostTriggerStartInst", "hostTriggerStartInstMask",
        "hostTriggerEndInst", "hostTriggerEndInstMask", "triggerSelector"};
    unsigned pcHighBits=config.iaddrWidth>32?config.iaddrWidth-32:0,pcLowBits=std::min(config.iaddrWidth,32u);
    const unsigned widths[]{1,1,pcHighBits,pcLowBits,pcHighBits,pcLowBits,32,32,32,32,
                            config.insnWidth,config.insnWidth,config.insnWidth,config.insnWidth,32};
    auto arg = [&](unsigned i) { return bank.getBodyBlock()->getArgument(i); };
    auto isSlot = [&](Value v, StringRef groupName, unsigned index, StringRef member) {
      auto f = v ? v.getDefiningOp<SubfieldOp>() : SubfieldOp();
      auto s = f ? f.getInput().getDefiningOp<SubindexOp>() : SubindexOp();
      auto g = s ? s.getInput().getDefiningOp<SubfieldOp>() : SubfieldOp();
      return f && f.getFieldName() == member && s && s.getIndex() == index &&
          g && g.getFieldName() == groupName && g.getInput() == arg(4);
    };
    Value states[15]; uint64_t addresses[15];
    for (unsigned i = 0; i < 15; ++i) {
      auto d = dyn_cast<DictionaryAttr>(registers[i]);
      auto offset = d ? d.getAs<IntegerAttr>("offset") : IntegerAttr();
      auto readable = d ? d.getAs<BoolAttr>("readable") : BoolAttr();
      auto writeable = d ? d.getAs<BoolAttr>("writeable") : BoolAttr();
      if (!d || d.getAs<StringAttr>("name") != words[i] || !offset || offset.getInt() != i * 4 ||
          !readable || readable.getValue() != (i < 2) || !writeable || !writeable.getValue())
        return reject("TracerV register order/permissions differ from its driver ABI");
      addresses[i] = start.getInt() + offset.getInt();
      unsigned matches = 0;
      for (auto reg : bank.getOps<RegResetOp>()) if (reg.getName() == words[i]) {
        auto init = reg.getResetValue().getDefiningOp<ConstantOp>();
        if (reg.getClockVal() != arg(0) || reg.getResetSignal() != arg(1) ||
            reg.getResult().getType() != uint(widths[i]) || !init || init.getValue() != (i == 1 ? 1 : 0))
          return reject("TracerV register width, host clock or reset differs");
        states[i] = reg.getResult(); ++matches;
      }
      if (matches != 1) return reject("TracerV register identity differs from its allocated word");
    }
    unsigned readsCount[15]{}, updates[15]{}, valids[15]{}, readies[15]{};
    for (auto connect : bank.getOps<StrictConnectOp>()) for (unsigned i = 0; i < 15; ++i) {
      auto src = connect.getSrc();
      if (isSlot(connect.getDest(),"read",i,"bits")) {
        auto pad = src.getDefiningOp<PadPrimOp>(); auto zero = src.getDefiningOp<ConstantOp>();
        if (i < 2 ? !pad || pad.getInput() != states[i] || pad.getAmount() != 32 :
            !zero || !zero.getValue().isZero()) return reject("TracerV read slot differs from its register permissions");
        ++readsCount[i];
      }
      if (connect.getDest() == states[i]) {
        auto mux = src.getDefiningOp<MuxPrimOp>();
        if (!mux || !isSlot(mux.getSel(),"write",i,"valid") || mux.getLow() != states[i])
          return reject("TracerV register update differs from its allocated write slot");
        Value data=mux.getHigh();
        if(!widths[i]) {
          auto tail=data.getDefiningOp<TailPrimOp>();
          if(!tail||tail.getAmount()!=32)return reject("TracerV zero-width register write differs");
          data=tail.getInput();
        } else if(widths[i]>32) {
          auto pad=data.getDefiningOp<PadPrimOp>();
          if(!pad||pad.getAmount()!=widths[i])return reject("TracerV wide register write differs");
          data=pad.getInput();
        } else {
          auto bits=data.getDefiningOp<BitsPrimOp>();
          if(!bits||bits.getLo()!=0||bits.getHi()!=widths[i]-1)return reject("TracerV register write truncation differs");
          data=bits.getInput();
        }
        if(!isSlot(data,"write",i,"bits"))
          return reject("TracerV register update differs from its allocated write slot");
        ++updates[i];
      }
      if (isSlot(connect.getDest(),"read",i,"valid") || isSlot(connect.getDest(),"write",i,"ready")) {
        auto one = src.getDefiningOp<ConstantOp>();
        if (!one || !one.getValue().isOne()) return reject("TracerV MCR slots must always be available");
        if (isSlot(connect.getDest(),"read",i,"valid")) ++valids[i]; else ++readies[i];
      }
    }
    for (unsigned i = 0; i < 15; ++i)
      if (readsCount[i] != 1 || updates[i] != 1 || valids[i] != 1 || readies[i] != 1)
        return reject("TracerV register has missing or ambiguous read/write drivers");
    out << "\n#ifdef GET_INCLUDES\n#include \"bridges/tracerv.h\"\n#endif // GET_INCLUDES\n"
           "#ifdef GET_SUBSTRUCT_CHECKS\n";
    for (unsigned i = 0; i < 15; ++i)
      out << "static_assert(offsetof(TRACERVBRIDGEMODULE_struct, " << words[i] << ") == " << i
          << " * sizeof(uint64_t), \"invalid " << words[i] << "\");\n";
    out << "static_assert(sizeof(TRACERVBRIDGEMODULE_struct) == 15 * sizeof(uint64_t), \"invalid structure\");\n"
        "#endif // TRACERVBRIDGEMODULE_checks\n#ifdef GET_BRIDGE_CONSTRUCTOR\n"
        "registry.add_widget(new tracerv_t(\n  simif,\n  *registry.get_stream_engine(),\nTRACERVBRIDGEMODULE_struct{\n";
    for (unsigned i = 0; i < 15; ++i) out << "    ." << words[i] << " = " << addresses[i] << ",\n";
    out << "},\n  " << widgetIndex << ",\n  args,\n  " << *driverIndex << ",\n  " << depth.getInt()
        << ",\n  " << key.getAs<IntegerAttr>("retireWidth").getInt() << ",\n  ClockInfo{\"";
    // Escape arbitrary clock names as C++ bytes, including quote and backslash.
    for (unsigned char ch : clockName.getValue()) {
      if (ch == '"' || ch == '\\') { out << '\\' << char(ch); }
      else if (ch >= 32 && ch < 127) out << char(ch);
      else { out << '\\' << char('0' + ((ch >> 6) & 7)) << char('0' + ((ch >> 3) & 7)) << char('0' + (ch & 7)); }
    }
    out << "\", " << multiplier.getInt() << "U, " << divisor.getInt() << "U}\n));\n#endif // GET_BRIDGE_CONSTRUCTOR\n";
  }
  out.flush(); OpBuilder b(circuit.getContext()); NamedAttrList updated(output);
  updated.set("body",b.getStringAttr(previous.getValue().str() + snippet));
  updated.set("goldengate.tracervHeader",b.getBoolAttr(true));
  SmallVector<Attribute> annotations(raw.begin(),raw.end()); annotations[outputIndex] = updated.getDictionary(circuit.getContext());
  circuit->setAttr("rawAnnotations",b.getArrayAttr(annotations)); return success();
}
