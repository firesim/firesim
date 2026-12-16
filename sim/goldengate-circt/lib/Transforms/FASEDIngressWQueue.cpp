// See LICENSE for license details.
// Oracle: IngressUnit.scala W Queue and credit increment, SFC Queue_8.
// Requires: uninstantiated GGFASEDIngressAWWrapper; retained annotations;
// exact W enqueue, host clock and qualified ingress reset boundaries;
// FASED W depth is twice the constructor maxWriteTransfer.
// Consumes: W enqueue. Produces: raw W dequeue before host issue ordering,
// and accepted-last-beat pulse for the future awCredits counter.
// Preserves: copied ports and annotation classes; consumed targets stay on sim.
// Mutates hierarchy/ports through FIRRTL registers, async RAM and connections.
// Reset clears pointer/full state only, including while the target is stalled.
// RAM writes accepted before a reset edge still occur. No flow/pipe bypass.
#include "goldengate/FASEDIngressWQueue.h"
#include "mlir/IR/Builders.h"
#include "goldengate/FASEDModelStage.h"
#include "goldengate/FASEDGeometry.h"
#include <functional>
using namespace mlir;
using namespace circt::firrtl;

static LogicalResult addFASEDIngressWQueueOne(CircuitOp circuit,unsigned modelIndex,unsigned modelCount,
    bool selected,bool validateOnly,std::string &error) {
  using namespace goldengate;
  FASEDModelStage stage(modelIndex,modelCount,selected,validateOnly,"FASEDIngressAWWrapper","FASEDIngressWQueueWrapper");
  const llvm::StringRef wrapperName=stage.wrapper;
  auto modelName=[&](llvm::StringRef base){return stage.name(base);};
  auto geometry = stage.geometry(circuit);
  if (!validFASEDGeometry(geometry)) {
    error = "invalid FASED W geometry";
    return failure();
  }
  unsigned depth = 2 * geometry.writeBeats;
  unsigned pointerBits = llvm::Log2_64_Ceil(depth);
  unsigned packedBits = geometry.dataBits + geometry.dataBits / 8 + geometry.idBits + 2;
  std::string queueName=modelName("GGFASEDIngressWQueue"+std::to_string(depth));
  auto reject = [&](llvm::StringRef reason) { error = reason.str(); return failure(); };
  if(!stage.accepts(circuit))
    return reject("FASED W ingress queue requires the active FASED AW ingress wrapper");
  FModuleOp inner, engine;
  for (auto &op : circuit.getBodyBlock()->getOperations()) {
    auto m = dyn_cast<FModuleLike>(&op);
    if (!m) continue;
    if (m.getModuleName() == queueName || m.getModuleName() == wrapperName)
      return reject("FASED W ingress queue or wrapper already exists");
    if (m.getModuleName() == modelName("GGFASEDTokenEngine")) engine = dyn_cast<FModuleOp>(&op);
    if (m.getModuleName() == circuit.getName()) inner = dyn_cast<FModuleOp>(&op);
  }
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!inner || !engine || !raw) return reject("FASED W ingress queue needs a top module and retained annotations");
  auto key = engine->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor");
  auto edge = goldengate::getFASEDEffectiveEdge(circuit, key);
  auto maxWrite = edge ? edge.getAs<IntegerAttr>("maxWriteTransfer") : IntegerAttr();
  if (!maxWrite || isa<BoolAttr>(maxWrite) || maxWrite.getValue().getBitWidth()>64 || maxWrite.getInt() <= 0 || maxWrite.getInt() > 256)
    return reject("FASED W ingress needs a positive maxWriteTransfer no larger than 256");
  auto *context = circuit.getContext();
  OpBuilder b(context);
  auto bit = UIntType::get(context, 1, false),
       word = UIntType::get(context, geometry.dataBits, false);
  auto payload = BundleType::get(
      context,
      {{b.getStringAttr("user"), false, bit},
       {b.getStringAttr("strb"),
        false,
        UIntType::get(context, geometry.dataBits / 8, false)},
       {b.getStringAttr("id"), false, UIntType::get(context, geometry.idBits, false)},
       {b.getStringAttr("last"), false, bit},
       {b.getStringAttr("data"), false, word}});
  auto token = BundleType::get(context, {{b.getStringAttr("ready"), true, bit},
      {b.getStringAttr("valid"), false, bit}, {b.getStringAttr("bits"), false, payload}});
  auto port = [&](llvm::StringRef name, Type type, Direction direction) -> std::optional<unsigned> {
    for (auto [i, p] : llvm::enumerate(inner.getPorts()))
      if (p.name == name && p.type == type && p.direction == direction) return i;
    return std::nullopt;
  };
  auto clock = port("hostClock", ClockType::get(context), Direction::In);
  auto output = port(modelName("fased_ingress_w_enq"), token, Direction::Out);
  auto reset = port(modelName("fased_ingress_reset"), bit, Direction::Out);
  if (!clock || !output || !reset)
    return reject("FASED W ingress queue needs hostClock, Decoupled data and queue reset");
  for (auto p : inner.getPorts())
    if (p.name == modelName("fased_ingress_w_deq") || p.name == modelName("fased_ingress_w_last_fire"))
      return reject("FASED W ingress queue boundary already exists");
  bool used = false;
  circuit.walk([&](InstanceOp i) { used |= i.getModuleName() == inner.getName(); });
  if (used) return reject("FASED W ingress queue needs an uninstantiated top");

  // Create hardware only after all boundary invariants have been checked.
  if(validateOnly)return success();
  Location loc = circuit.getLoc();
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  SmallVector<PortInfo> queuePorts{{b.getStringAttr("clock"), ClockType::get(context), Direction::In},
      {b.getStringAttr("reset"), bit, Direction::In},
      {b.getStringAttr("enq"), token, Direction::In}, {b.getStringAttr("deq"), token, Direction::Out},
      {b.getStringAttr("enq_last_fire"), bit, Direction::Out}};
  auto queue = b.create<FModuleOp>(loc, b.getStringAttr(queueName), ConventionAttr::get(context, Convention::Internal), queuePorts);
  b.setInsertionPointToStart(queue.getBodyBlock());
  auto arg = [&](unsigned i) { return queue.getBodyBlock()->getArgument(i); };
  auto field = [&](Value v, llvm::StringRef n) -> Value { return b.create<SubfieldOp>(loc, v, n); };
  auto connect = [&](Value dest, Value src) { b.create<StrictConnectOp>(loc, dest, src); };
  auto constant = [&](unsigned width, uint64_t n) -> Value {
    return b.create<ConstantOp>(loc, UIntType::get(context, width, false), APInt(width, n));
  };
  auto reg = [&](unsigned width, llvm::StringRef name) -> Value {
    return b.create<RegResetOp>(loc, UIntType::get(context, width, false), arg(0), arg(1), constant(width, 0), name).getResult();
  };
  auto mux = [&](Value c, Value yes, Value no) -> Value { return b.create<MuxPrimOp>(loc, c, yes, no); };
  auto both = [&](Value a, Value c) -> Value { return b.create<AndPrimOp>(loc, a, c); };
  Value enqPtr = reg(pointerBits, "enq_ptr_value"),
        deqPtr = reg(pointerBits, "deq_ptr_value");
  Value maybeFull = reg(1, "maybe_full");
  Value equal = b.create<EQPrimOp>(loc, enqPtr, deqPtr);
  Value full = both(equal, maybeFull), empty = both(equal, b.create<NotPrimOp>(loc, maybeFull));
  Value ready = b.create<NotPrimOp>(loc, full), valid = b.create<NotPrimOp>(loc, empty);
  Value push = both(ready, field(arg(2), "valid")), pop = both(valid, field(arg(3), "ready"));
  connect(field(arg(2), "ready"), ready); connect(field(arg(3), "valid"), valid);
  auto increment = [&](Value pointer) -> Value {
    Value incremented = b.create<BitsPrimOp>(
        loc,
        b.create<AddPrimOp>(loc, pointer, constant(pointerBits, 1)),
        pointerBits - 1,
        0);
    return b.create<MuxPrimOp>(
        loc,
        b.create<EQPrimOp>(loc, pointer, constant(pointerBits, depth - 1)),
        constant(pointerBits, 0),
        incremented);
  };
  connect(enqPtr, mux(push, increment(enqPtr), enqPtr));
  connect(deqPtr, mux(pop, increment(deqPtr), deqPtr));
  connect(maybeFull, mux(b.create<XorPrimOp>(loc, push, pop), push, maybeFull));

  SmallVector<Type> memoryTypes{
      MemOp::getTypeForPort(depth,
                            UIntType::get(context, packedBits, false),
                            MemOp::PortKind::Read),
      MemOp::getTypeForPort(depth,
                            UIntType::get(context, packedBits, false),
                            MemOp::PortKind::Write)};
  SmallVector<Attribute> memoryNames{b.getStringAttr("read"), b.getStringAttr("write")};
  auto ram = b.create<MemOp>(
      loc, memoryTypes, 0, 1, depth, RUWAttr::Undefined, memoryNames, "ram");
  Value reader = ram.getResult(0), writer = ram.getResult(1);
  connect(field(reader, "clk"), arg(0)); connect(field(reader, "en"), constant(1, 1));
  connect(field(reader, "addr"), deqPtr);
  Value readData = field(reader, "data"), deqBits = field(arg(3), "bits");
  unsigned low = 0;
  for (auto e : llvm::reverse(payload.getElements())) {
    unsigned width = *cast<UIntType>(e.type).getWidth();
    connect(field(deqBits, e.name), b.create<BitsPrimOp>(loc, readData, low + width - 1, low));
    low += width;
  }
  connect(field(writer, "clk"), arg(0)); connect(field(writer, "en"), push);
  connect(field(writer, "addr"), enqPtr); connect(field(writer, "mask"), constant(1, 1));
  Value enqBits = field(arg(2), "bits");
  Value packed;
  for (auto e : payload.getElements()) {
    Value leaf = field(enqBits, e.name);
    packed = packed ? b.create<CatPrimOp>(loc, packed, leaf).getResult() : leaf;
  }
  connect(field(writer, "data"), packed);
  connect(arg(4), both(push, field(enqBits, "last")));
  // Reset flushes pointers and maybe_full, not RAM. A pre-edge accepted push
  // still writes during reset, just as the SFC Queue_8 does.

  SmallVector<PortInfo> ports;
  SmallVector<unsigned> copied;
  for (auto [i, p] : llvm::enumerate(inner.getPorts()))
    if (i != *output) {
      copied.push_back(i); ports.push_back(p);
    }
  unsigned hostOutput = ports.size();
  ports.push_back({b.getStringAttr(modelName("fased_ingress_w_deq")), token, Direction::Out});
  ports.push_back({b.getStringAttr(modelName("fased_ingress_w_last_fire")), bit, Direction::Out});
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper = b.create<FModuleOp>(loc, b.getStringAttr(wrapperName), inner.getConventionAttr(), ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim = b.create<InstanceOp>(loc, inner, "sim");
  auto wQueue = b.create<InstanceOp>(loc, queue, "wQueue");
  auto outer = [&](unsigned i) { return wrapper.getBodyBlock()->getArgument(llvm::find(copied, i) - copied.begin()); };
  for (auto [j, i] : llvm::enumerate(copied)) {
    auto p = inner.getPortDirection(i); Value external = wrapper.getBodyBlock()->getArgument(j);
    b.create<ConnectOp>(loc, p == Direction::In ? sim.getResult(i) : external,
                             p == Direction::In ? external : sim.getResult(i));
  }
  connect(wQueue.getResult(0), outer(*clock));
  connect(wQueue.getResult(1), sim.getResult(*reset));
  b.create<ConnectOp>(loc, wQueue.getResult(2), sim.getResult(*output));
  b.create<ConnectOp>(loc, wrapper.getBodyBlock()->getArgument(hostOutput), wQueue.getResult(3));

  connect(wrapper.getBodyBlock()->getArgument(hostOutput + 1), wQueue.getResult(4));

  std::string oldPrefix = "~" + circuit.getName().str(), newPrefix = "~" + wrapperName.str();
  std::string modulePrefix = "|" + inner.getName().str() + ">";
  std::function<Attribute(Attribute)> retarget = [&](Attribute attr) -> Attribute {
    if (auto s = dyn_cast<StringAttr>(attr)) {
      auto value = s.getValue();
      if (value == oldPrefix) return b.getStringAttr(newPrefix);
      if (!value.consume_front(oldPrefix + "|")) return attr;
      std::string suffix = "|" + value.str(); llvm::StringRef ref(suffix);
      if (ref.consume_front(modulePrefix)) {
        auto name = ref.take_front(ref.find_first_of(".["));
        for (auto i : copied) if (name == inner.getPortName(i)) {
          suffix.replace(0, modulePrefix.size(), "|" + wrapperName.str() + ">"); break;
        }
      }
      return b.getStringAttr(newPrefix + suffix);
    }
    if (auto a = dyn_cast<ArrayAttr>(attr)) {
      SmallVector<Attribute> values; for (auto v : a) values.push_back(retarget(v)); return b.getArrayAttr(values);
    }
    if (auto d = dyn_cast<DictionaryAttr>(attr)) {
      NamedAttrList values; for (auto v : d) values.set(v.getName(), retarget(v.getValue())); return values.getDictionary(context);
    }
    return attr;
  };
  SmallVector<Attribute> annotations; for (auto a : raw) annotations.push_back(retarget(a));
  circuit->setAttr("rawAnnotations", b.getArrayAttr(annotations)); circuit.setName(wrapperName);
  return success();
}

LogicalResult goldengate::addFASEDIngressWQueue(CircuitOp circuit,std::string &error) {
  return runFASEDModelStage(circuit,error,addFASEDIngressWQueueOne);
}
