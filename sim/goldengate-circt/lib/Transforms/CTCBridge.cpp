// See LICENSE for license details.
#include "goldengate/CTCBridge.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/CPUStreamQueue.h"
#include "goldengate/RetainedAnnotationLiterals.h"
#include "goldengate/TargetUtils.h"
#include "mlir/IR/Builders.h"
#include <functional>
#include <set>

using namespace mlir;
using namespace circt::firrtl;

namespace {
constexpr StringLiteral widgetClass = "firechip.goldengateimplementations.CTCBridgeModule";
constexpr unsigned tokenWidth = 68;
constexpr unsigned packetWidth = 512;
constexpr unsigned tokensPerPacket = 7;

struct BridgeBuilder {
  CircuitOp circuit;
  OpBuilder b;
  Location loc;
  MLIRContext *ctx;
  UIntType bit;

  explicit BridgeBuilder(CircuitOp c)
      : circuit(c), b(c.getContext()), loc(c.getLoc()), ctx(c.getContext()),
        bit(uintType(1)) {}
  UIntType uintType(unsigned width) { return UIntType::get(ctx, width, false); }
  BundleType decoupled(FIRRTLBaseType payload) {
    return BundleType::get(ctx, {{b.getStringAttr("ready"), true, bit},
        {b.getStringAttr("valid"), false, bit}, {b.getStringAttr("bits"), false, payload}});
  }
  PortInfo port(StringRef name, Type type, Direction direction = Direction::In) {
    return {b.getStringAttr(name), type, direction};
  }
  Value field(Value value, StringRef name) { return b.create<SubfieldOp>(loc, value, name); }
  Value constant(unsigned width, uint64_t value) {
    return b.create<ConstantOp>(loc, uintType(width), APInt(width, value));
  }
  Value bits(Value v, unsigned lo, unsigned width = 1) {
    return b.create<BitsPrimOp>(loc, v, lo + width - 1, lo);
  }
  Value cat(Value hi, Value lo) { return b.create<CatPrimOp>(loc, hi, lo); }
  Value both(Value a, Value d) { return b.create<AndPrimOp>(loc, a, d); }
  Value neg(Value a) { return b.create<NotPrimOp>(loc, a); }
  Value mux(Value c, Value yes, Value no) { return b.create<MuxPrimOp>(loc, c, yes, no); }
  Value equals(Value a, Value d) { return b.create<EQPrimOp>(loc, a, d); }
  Value regReset(unsigned width, Value clock, Value reset, StringRef name) {
    return b.create<RegResetOp>(loc, uintType(width), clock, reset,
        constant(width, 0), name).getResult();
  }
  void connect(Value d, Value s) { b.create<StrictConnectOp>(loc, d, s); }

  FModuleOp makeModule(StringRef name, ArrayRef<PortInfo> ports) {
    b.setInsertionPointToEnd(circuit.getBodyBlock());
    auto module = b.create<FModuleOp>(loc, b.getStringAttr(name),
                                     ConventionAttr::get(ctx, Convention::Internal), ports);
    b.setInsertionPointToStart(module.getBodyBlock());
    return module;
  }

  // Chisel Queue(10) uses a combinational RAM read, no bypass and no
  // full-queue ready coupling. Only host reset flushes pointers.
  FModuleOp tokenQueue() {
    constexpr unsigned depth = 10, ptrWidth = 4;
    auto word = uintType(tokenWidth);
    auto q = makeModule("GGCTCTokenQueue10",
        {port("clock", ClockType::get(ctx)), port("reset", bit),
         port("enq", decoupled(word)), port("deq", decoupled(word), Direction::Out)});
    auto clock = q.getArgument(0), reset = q.getArgument(1);
    auto enq = q.getArgument(2), deq = q.getArgument(3);
    auto wptr = regReset(ptrWidth, clock, reset, "writePointer");
    auto rptr = regReset(ptrWidth, clock, reset, "readPointer");
    auto maybeFull = regReset(1, clock, reset, "maybeFull");
    auto same = equals(wptr, rptr);
    auto ready = neg(both(same, maybeFull)), valid = neg(both(same, neg(maybeFull)));
    auto push = both(ready, field(enq, "valid")), pop = both(valid, field(deq, "ready"));
    auto advance = [&](Value p) {
      return mux(equals(p, constant(ptrWidth, depth - 1)), constant(ptrWidth, 0),
          bits(b.create<AddPrimOp>(loc, p, constant(ptrWidth, 1)), 0, ptrWidth));
    };
    connect(wptr, mux(push, advance(wptr), wptr));
    connect(rptr, mux(pop, advance(rptr), rptr));
    connect(maybeFull, mux(b.create<XorPrimOp>(loc, push, pop), push, maybeFull));
    connect(field(enq, "ready"), ready);
    connect(field(deq, "valid"), valid);
    SmallVector<Type> memTypes{MemOp::getTypeForPort(depth, word, MemOp::PortKind::Read),
                               MemOp::getTypeForPort(depth, word, MemOp::PortKind::Write)};
    SmallVector<Attribute> names{b.getStringAttr("read"), b.getStringAttr("write")};
    auto ram = b.create<MemOp>(loc, memTypes, 0, 1, depth, RUWAttr::Undefined, names, "ram");
    auto rd = ram.getResult(0), wr = ram.getResult(1);
    connect(field(rd, "clk"), clock);
    connect(field(rd, "en"), constant(1, 1));
    connect(field(rd, "addr"), rptr);
    connect(field(deq, "bits"), field(rd, "data"));
    connect(field(wr, "clk"), clock);
    connect(field(wr, "en"), push);
    connect(field(wr, "addr"), wptr);
    connect(field(wr, "mask"), constant(1, 1));
    connect(field(wr, "data"), field(enq, "bits"));
    return q;
  }

  // PCIePacket packs six field vectors, with the earliest token at the
  // least-significant position in each vector and 36 low padding bits.
  FModuleOp packetAdapter(bool encode) {
    auto adapter = makeModule(encode ? "GGCTCEncoder" : "GGCTCDecoder",
        {port("clock", ClockType::get(ctx)), port("reset", bit),
         port("in", decoupled(uintType(encode ? tokenWidth : packetWidth))),
         port("out", decoupled(uintType(encode ? packetWidth : tokenWidth)), Direction::Out)});
    auto clock = adapter.getArgument(0), reset = adapter.getArgument(1);
    auto in = adapter.getArgument(2), out = adapter.getArgument(3);
    auto counter = regReset(3, clock, reset, "tokenIndex");
    auto pos = [&](unsigned index) { return equals(counter, constant(3, index)); };
    auto last = pos(tokensPerPacket - 1);
    auto inValid = field(in, "valid"), outReady = field(out, "ready");
    auto inReady = encode ? mux(last, outReady, constant(1, 1)) : both(last, outReady);
    connect(field(in, "ready"), inReady);
    connect(field(out, "valid"), encode ? both(last, inValid) : inValid);
    auto advance = both(inValid, encode ? inReady : outReady);
    auto next = mux(last, constant(3, 0), bits(b.create<AddPrimOp>(loc, counter, constant(3, 1)), 0, 3));
    connect(counter, mux(advance, next, counter));

    // Least-significant fields first: manager ready, valid, data, then client.
    constexpr unsigned widths[]{1, 1, 32, 1, 1, 32};
    auto payload = field(in, "bits");
    unsigned tokenOffset = 0, packetOffset = 36;
    if (encode) {
      SmallVector<Value> history;
      for (unsigned i = 0; i + 1 < tokensPerPacket; ++i) {
        auto r = b.create<RegOp>(loc, uintType(tokenWidth), clock,
                                "token_" + std::to_string(i)).getResult();
        connect(r, mux(both(pos(i), inValid), payload, r));
        history.push_back(r);
      }
      history.push_back(payload);
      auto packed = constant(36, 0);
      for (auto width : widths) {
        for (auto token : history)
          packed = cat(bits(token, tokenOffset, width), packed);
        tokenOffset += width;
      }
      connect(field(out, "bits"), packed);
    } else {
      Value decoded;
      for (auto width : widths) {
        auto selected = bits(payload, packetOffset, width);
        for (unsigned i = 1; i < tokensPerPacket; ++i)
          selected = mux(pos(i), bits(payload, packetOffset + width * i, width), selected);
        decoded = decoded ? cat(selected, decoded) : selected;
        packetOffset += tokensPerPacket * width;
      }
      connect(field(out, "bits"), decoded);
    }
    return adapter;
  }

  FModuleOp registers() {
    auto lane = decoupled(uintType(32));
    auto lanes = FVectorType::get(lane, 1);
    auto mcr = BundleType::get(ctx, {{b.getStringAttr("read"), false, lanes},
        {b.getStringAttr("write"), true, lanes},
        {b.getStringAttr("wstrb"), true, uintType(4)}});
    auto bank = makeModule("GGCTCMMIOBank",
        {port("clock", ClockType::get(ctx)), port("doneValue", bit),
         port("mcr", mcr, Direction::Out)});
    bank->setAttr("goldengate.mmioRegisters", b.getArrayAttr({b.getDictionaryAttr({
        b.getNamedAttr("name", b.getStringAttr("done")),
        b.getNamedAttr("offset", b.getI32IntegerAttr(0)),
        b.getNamedAttr("readable", b.getBoolAttr(true)),
        b.getNamedAttr("writeable", b.getBoolAttr(true))})}));
    // Widget.bindReg samples a driven register and gives MMIO writes priority.
    Value done = b.create<RegOp>(loc, bit, bank.getArgument(0), "done").getResult();
    auto slot = [&](StringRef direction) -> Value {
      return b.create<SubindexOp>(loc, field(bank.getArgument(2), direction), 0);
    };
    auto read = slot("read"), write = slot("write");
    connect(done, mux(field(write, "valid"), bits(field(write, "bits"), 0),
                      bank.getArgument(1)));
    connect(field(read, "bits"), b.create<PadPrimOp>(loc, done, 32));
    connect(field(read, "valid"), constant(1, 1));
    connect(field(write, "ready"), constant(1, 1));
    return bank;
  }
};

struct Endpoint {
  StringLiteral local;
  StringLiteral channelClass;
  bool source;
};
constexpr Endpoint channels[]{
    {"reset", goldengate::AnnotationClasses::PipeChannel, true},
    {"ctc_io_client_flit_out_fwd", goldengate::AnnotationClasses::DecoupledForwardChannel, true},
    {"ctc_io_client_flit_in_rev", goldengate::AnnotationClasses::DecoupledReverseChannel, true},
    {"ctc_io_manager_flit_out_fwd", goldengate::AnnotationClasses::DecoupledForwardChannel, true},
    {"ctc_io_manager_flit_in_rev", goldengate::AnnotationClasses::DecoupledReverseChannel, true},
    {"ctc_io_client_flit_in_fwd", goldengate::AnnotationClasses::DecoupledForwardChannel, false},
    {"ctc_io_client_flit_out_rev", goldengate::AnnotationClasses::DecoupledReverseChannel, false},
    {"ctc_io_manager_flit_in_fwd", goldengate::AnnotationClasses::DecoupledForwardChannel, false},
    {"ctc_io_manager_flit_out_rev", goldengate::AnnotationClasses::DecoupledReverseChannel, false},
};
} // namespace

LogicalResult goldengate::attachCTCBridge(CircuitOp circuit, std::string &error) {
  auto reject = [&](StringRef message) { error = message.str(); return failure(); };
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!raw) return reject("CTC bridge discovery requires retained annotations");
  DictionaryAttr bridge;
  for (auto attr : raw) {
    auto a = dyn_cast<DictionaryAttr>(attr);
    if (!a || a.getAs<StringAttr>("class") != AnnotationClasses::BridgeIO ||
        a.getAs<StringAttr>("widgetClass") != widgetClass)
      continue;
    if (bridge || a.get("widgetConstructorKey"))
      return reject("CTC requires one constructor-free bridge");
    bridge = a;
  }
  if (!bridge) return success();

  constexpr StringLiteral wrapperName = "GGCTCBridgeWrapper";
  FModuleOp inner;
  for (auto m : circuit.getOps<FModuleLike>()) {
    if (m.getModuleName() == circuit.getName()) inner = dyn_cast<FModuleOp>(m.getOperation());
    if (m.getModuleName().starts_with("GGCTC"))
      return reject("CTC module names already exist");
  }
  if (!inner) return reject("CTC requires an internal active top");
  auto mapping = bridge.getAs<DictionaryAttr>("channelMapping");
  if (!mapping || mapping.size() != std::size(channels))
    return reject("CTC channel mapping must have four ready/valid pairs and reset");

  BridgeBuilder g(circuit);
  auto &b = g.b;
  auto resetToken = g.decoupled(g.bit);
  auto flit = BundleType::get(g.ctx, {{b.getStringAttr("valid"), false, g.bit},
                                      {b.getStringAttr("bits"), false, g.uintType(32)}});
  auto flitToken = g.decoupled(flit);
  SmallVector<unsigned> channelPorts;
  SmallVector<DictionaryAttr> channelInfo;
  SmallVector<StringAttr> bitTargets, validTargets;
  std::set<unsigned> consumed;
  StringAttr clock;
  for (auto endpoint : channels) {
    auto global = mapping.getAs<StringAttr>(endpoint.local);
    DictionaryAttr channel;
    for (auto attr : raw) {
      auto a = dyn_cast<DictionaryAttr>(attr);
      if (!a || !global || a.getAs<StringAttr>("class") != AnnotationClasses::ChannelConnection ||
          a.getAs<StringAttr>("globalName") != global)
        continue;
      if (channel) return reject("Duplicate CTC channel");
      channel = a;
    }
    auto info = channel ? channel.getAs<DictionaryAttr>("channelInfo") : DictionaryAttr{};
    auto ends = channel ? channel.getAs<ArrayAttr>(endpoint.source ? "sources" : "sinks") : ArrayAttr{};
    auto opposite = channel ? channel.getAs<ArrayAttr>(endpoint.source ? "sinks" : "sources") : ArrayAttr{};
    bool forward = endpoint.channelClass == AnnotationClasses::DecoupledForwardChannel;
    bool reset = endpoint.channelClass == AnnotationClasses::PipeChannel;
    auto latency = info ? info.getAs<IntegerAttr>("latency") : IntegerAttr{};
    auto domain = channel ? channel.getAs<StringAttr>("clock") : StringAttr{};
    if (!info || info.getAs<StringAttr>("class") != endpoint.channelClass ||
        (reset && (!latency || latency.getInt() != 1)) || !domain ||
        (clock && domain != clock) || !ends || ends.size() != (forward ? 2u : 1u) ||
        (opposite && !opposite.empty()))
      return reject("CTC channel shape or target clock differs from HostPort");
    clock = domain;
    auto target = dyn_cast<StringAttr>(ends[0]);
    auto resolved = target ? resolveAnnotationTarget(circuit, target.getValue(), error) : std::nullopt;
    auto type = forward ? flitToken : resetToken;
    unsigned base = type.getFieldID(2);
    if (!resolved || resolved->module != inner || !resolved->port ||
        inner.getPortDirection(*resolved->port) != (endpoint.source ? Direction::Out : Direction::In) ||
        inner.getPortType(*resolved->port) != type ||
        resolved->fieldID != base + (forward ? flit.getFieldID(1) : 0) ||
        !consumed.insert(*resolved->port).second)
      return reject("CTC channel must bind a distinct typed port on the active top");
    StringAttr valid;
    if (forward) {
      valid = dyn_cast<StringAttr>(ends[1]);
      auto v = valid ? resolveAnnotationTarget(circuit, valid.getValue(), error) : std::nullopt;
      if (!v || v->module != inner || v->port != resolved->port ||
          v->fieldID != base + flit.getFieldID(0))
        return reject("CTC forward valid must bind its own flit token");
    }
    channelPorts.push_back(*resolved->port);
    channelInfo.push_back(info);
    bitTargets.push_back(target);
    validTargets.push_back(valid);
  }
  for (auto [data, ready] : {std::pair{1u, 6u}, {3u, 8u}, {5u, 2u}, {7u, 4u}}) {
    auto source = channels[data].source;
    if (channelInfo[data].getAs<StringAttr>(source ? "readySink" : "readySource") != bitTargets[ready] ||
        channelInfo[data].getAs<StringAttr>(source ? "validSource" : "validSink") != validTargets[data])
      return reject("CTC ready/valid pair does not identify the same interface");
  }

  SmallVector<PortInfo> ports;
  SmallVector<unsigned> copied;
  std::optional<unsigned> hostClock, hostReset;
  for (auto [i, p] : llvm::enumerate(inner.getPorts())) {
    if (p.name.getValue().starts_with("ctc_")) return reject("CTC boundary already exists");
    if (consumed.count(i)) continue;
    if (p.name == "hostClock" && isa<ClockType>(p.type) && p.direction == Direction::In)
      hostClock = ports.size();
    if (p.name == "hostReset" && p.type == g.bit && p.direction == Direction::In)
      hostReset = ports.size();
    copied.push_back(i);
    ports.push_back(p);
  }
  bool used = false;
  circuit.walk([&](InstanceOp i) { used |= i.getModuleName() == inner.getName(); });
  if (!hostClock || !hostReset || used)
    return reject("CTC requires uninstantiated host clock and host reset ports");

  auto tokens = g.tokenQueue();
  auto encoder = g.packetAdapter(true), decoder = g.packetAdapter(false);
  auto packets = createCPUStreamQueue3072(circuit, "GGCTCCPUStreamQueue3072");
  auto registers = g.registers();
  unsigned outPort = ports.size(), inPort = outPort + 1, countPort = inPort + 1;
  auto packet = g.decoupled(g.uintType(packetWidth));
  ports.append({g.port("ctc_to_host_stream", packet, Direction::Out),
                g.port("ctc_from_host_stream", packet),
                g.port("ctc_to_host_stream_count", g.uintType(12), Direction::Out),
                g.port("ctc_from_host_stream_count", g.uintType(12), Direction::Out),
                g.port("ctc_mcr", registers.getPortType(2), Direction::Out)});
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper = b.create<FModuleOp>(g.loc, b.getStringAttr(wrapperName), inner.getConventionAttr(), ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim = b.create<InstanceOp>(g.loc, inner, "sim");
  for (auto [out, in] : llvm::enumerate(copied)) {
    bool input = inner.getPortDirection(in) == Direction::In;
    Value arg = wrapper.getArgument(out), endpoint = sim.getResult(in);
    b.create<ConnectOp>(g.loc, input ? endpoint : arg, input ? arg : endpoint);
  }
  auto instance = [&](FModuleOp module, StringRef name) {
    auto i = b.create<InstanceOp>(g.loc, module, name);
    g.connect(i.getResult(0), wrapper.getArgument(*hostClock));
    g.connect(i.getResult(1), wrapper.getArgument(*hostReset));
    return i;
  };
  auto inTokens = instance(tokens, "fromHostTokens"), outTokens = instance(tokens, "toHostTokens");
  auto pack = instance(encoder, "encode"), unpack = instance(decoder, "decode");
  auto inPackets = instance(packets, "fromHostPackets"), outPackets = instance(packets, "toHostPackets");
  for (auto [input, fifo] : {std::pair{true, inPackets}, {false, outPackets}})
    fifo->setAttr("goldengate.streamParameters", b.getDictionaryAttr({
        b.getNamedAttr("name", b.getStringAttr(input ? "CTCBRIDGEMODULE_0_from_cpu_stream" :
                                                       "CTCBRIDGEMODULE_0_to_cpu_stream")),
        b.getNamedAttr("direction", b.getStringAttr(input ? "fromHostCPU" : "toHostCPU")),
        b.getNamedAttr("depth", b.getI64IntegerAttr(3072)),
        b.getNamedAttr("widthBytes", b.getI64IntegerAttr(64))}));
  auto mmio = b.create<InstanceOp>(g.loc, registers, "controlRegisters");
  g.connect(mmio.getResult(0), wrapper.getArgument(*hostClock));
  b.create<ConnectOp>(g.loc, wrapper.getArgument(countPort + 2), mmio.getResult(2));
  b.create<ConnectOp>(g.loc, inPackets.getResult(2), wrapper.getArgument(inPort));
  b.create<ConnectOp>(g.loc, unpack.getResult(2), inPackets.getResult(3));
  b.create<ConnectOp>(g.loc, inTokens.getResult(2), unpack.getResult(3));
  b.create<ConnectOp>(g.loc, pack.getResult(2), outTokens.getResult(3));
  b.create<ConnectOp>(g.loc, outPackets.getResult(2), pack.getResult(3));
  b.create<ConnectOp>(g.loc, wrapper.getArgument(outPort), outPackets.getResult(3));
  g.connect(wrapper.getArgument(countPort), outPackets.getResult(4));
  g.connect(wrapper.getArgument(countPort + 1), inPackets.getResult(4));

  auto ch = [&](unsigned index) { return sim.getResult(channelPorts[index]); };
  auto data = [&](unsigned index) { return g.field(ch(index), "bits"); };
  auto flitData = [&](unsigned index) { return g.field(data(index), "bits"); };
  auto flitValid = [&](unsigned index) { return g.field(data(index), "valid"); };
  auto outEnq = outTokens.getResult(2), inDeq = inTokens.getResult(3);
  auto all = [&](unsigned begin, unsigned end, unsigned except, StringRef member, Value gate) {
    for (unsigned i = begin; i < end; ++i)
      if (i != except) gate = g.both(gate, g.field(ch(i), member));
    return gate;
  };
  unsigned sourceCount = 5, totalChannels = std::size(channels);
  auto valid = all(0, sourceCount, totalChannels, "valid", g.constant(1, 1));
  auto ready = all(sourceCount, totalChannels, totalChannels, "ready", g.constant(1, 1));
  for (unsigned i = 0; i < sourceCount; ++i)
    g.connect(g.field(ch(i), "ready"), all(0, sourceCount, i, "valid", g.field(outEnq, "ready")));
  for (unsigned i = sourceCount; i < totalChannels; ++i)
    g.connect(g.field(ch(i), "valid"), all(sourceCount, totalChannels, i, "ready", g.field(inDeq, "valid")));
  g.connect(g.field(outEnq, "valid"), valid);
  g.connect(g.field(inDeq, "ready"), ready);
  auto packFlit = [&](unsigned index, unsigned readyIndex) {
    return g.cat(flitData(index), g.cat(flitValid(index), data(readyIndex)));
  };
  g.connect(g.field(outEnq, "bits"), g.cat(packFlit(1, 2), packFlit(3, 4)));

  auto incoming = g.field(inDeq, "bits");
  // Peer manager drives the local client, and peer client drives the manager.
  for (auto [forward, reverse, offset] : {std::tuple{5u, 6u, 0u}, {7u, 8u, 34u}}) {
    g.connect(flitData(forward), g.bits(incoming, offset + 2, 32));
    g.connect(flitValid(forward), g.bits(incoming, offset + 1));
    g.connect(data(reverse), g.bits(incoming, offset));
  }
  g.connect(mmio.getResult(1), g.neg(g.both(valid, ready)));

  std::string oldRoot = "~" + circuit.getName().str(), newRoot = "~" + wrapperName.str();
  std::string oldPort = "|" + inner.getName().str() + ">", newPort = "|" + wrapperName.str() + ">";
  std::function<Attribute(Attribute)> retarget = [&](Attribute attr) -> Attribute {
    if (auto text = dyn_cast<StringAttr>(attr)) {
      auto value = text.getValue();
      if (value == oldRoot) return b.getStringAttr(newRoot);
      if (!value.consume_front(oldRoot + "|")) return attr;
      std::string tail = "|" + value.str();
      StringRef target(tail);
      if (target.consume_front(oldPort)) {
        auto name = target.take_front(target.find_first_of(".["));
        if (llvm::any_of(copied, [&](unsigned index) { return inner.getPortName(index) == name; }))
          tail.replace(0, oldPort.size(), newPort);
      }
      return b.getStringAttr(newRoot + tail);
    }
    if (auto array = dyn_cast<ArrayAttr>(attr)) {
      SmallVector<Attribute> entries;
      for (auto a : array) entries.push_back(retarget(a));
      return b.getArrayAttr(entries);
    }
    if (auto dict = dyn_cast<DictionaryAttr>(attr)) {
      NamedAttrList entries;
      for (auto item : dict)
        entries.set(item.getName(), isRetainedAnnotationLiteral(item.getName().getValue()) ?
            item.getValue() : retarget(item.getValue()));
      return entries.getDictionary(g.ctx);
    }
    return attr;
  };
  circuit->setAttr("rawAnnotations", retarget(raw));
  circuit.setName(wrapperName);
  return success();
}
