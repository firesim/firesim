// See LICENSE for license details.
// Oracle: FASEDMemoryTimingModel.scala:580-587 and MCRIO.bindReg.
// Materialization requires a free bank symbol and preserves top/annotations.
// Attachment requires an uninstantiated functional-model wrapper, exact
// host clock/reset and recorded 64/4-bit host response bundles, positive
// retained maxFlight. The two error codes do not depend on queue capacity.
// Annotations consumed: none.
// Annotations produced: none; all retained targets explicitly retargeted.
// IR mutations: two host-clock UInt<2> reset registers, read-only decoded
// MCR lanes at byte offsets 76/80 and a wrapper observing response handshakes.
// Analyses required: preceding FASED read/write response mapping; no cache.
// Analyses preserved: existing model/channel identity and constructor key.
// Output invariants: accepted errors capture the current R response code,
// including the SFC B-error capture behavior; zero-extended readback, host
// reset priority, nonfatal diagnostics on writes outside reset, copied ports
// unchanged. Match the SFC emitted host RTL, which prints without stopping.
#include "goldengate/FASEDResponseErrors.h"
#include "mlir/IR/Builders.h"
#include "goldengate/FASEDBankStage.h"
#include <functional>
#include <tuple>
using namespace mlir;
using namespace circt::firrtl;

namespace {
constexpr llvm::StringLiteral bankName = "GGFASEDResponseErrors";
constexpr llvm::StringLiteral controlName = "fased_response_errors_mcr";
SmallVector<PortInfo> responseErrorPorts(MLIRContext *ctx) {
  OpBuilder b(ctx);
  auto uint = [&](unsigned width) { return UIntType::get(ctx, width, false); };
  auto bit = uint(1);
  auto token = [&](FIRRTLBaseType payload) {
    return BundleType::get(ctx, {{b.getStringAttr("ready"), true, bit},
        {b.getStringAttr("valid"), false, bit}, {b.getStringAttr("bits"), false, payload}});
  };
  auto words = FVectorType::get(token(uint(32)), 2);
  auto mcr = BundleType::get(ctx, {{b.getStringAttr("read"), false, words},
      {b.getStringAttr("write"), true, words}, {b.getStringAttr("wstrb"), true, uint(4)}});
  SmallVector<PortInfo> ports{{b.getStringAttr("clock"), ClockType::get(ctx), Direction::In},
      {b.getStringAttr("reset"), bit, Direction::In}};
  for (auto name : {"rValid", "rReady", "bValid", "bReady"})
    ports.push_back({b.getStringAttr(name), bit, Direction::In});
  for (auto name : {"rResp", "bResp"})
    ports.push_back({b.getStringAttr(name), uint(2), Direction::In});
  ports.push_back({b.getStringAttr("mcr"), mcr, Direction::Out});
  return ports;
}
LogicalResult attachmentTop(CircuitOp circuit,const goldengate::FASEDModelStage &stage, FModuleOp &inner,
    unsigned (&indices)[4], std::string &error) {
  auto modelName=[&](llvm::StringRef name){return stage.name(name);};
  auto reject = [&](llvm::StringRef s) { error = s.str(); return failure(); };
  if(!stage.accepts(circuit))
    return reject("FASED response errors require the active functional-model register wrapper");
  FModuleOp engine;
  for (auto m : circuit.getOps<FModuleLike>()) {
    if (m.getName() == stage.wrapper)
      return reject("FASED response errors wrapper already exists");
    if (m.getName() == circuit.getName()) inner = dyn_cast<FModuleOp>(m.getOperation());
    if (m.getName() == modelName("GGFASEDTokenEngine")) engine = dyn_cast<FModuleOp>(m.getOperation());
  }
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!inner || !raw) return reject("FASED response errors need a top and retained annotations");
  auto key = goldengate::getFASEDStageConstructor(circuit,stage);
  auto geometry=goldengate::getFASEDGeometryFromConstructor(key, goldengate::getFASEDConfiguredCapacity(circuit));
  if(!goldengate::validFASEDGeometry(geometry))return reject("invalid FASED response-error geometry");
  auto edge = goldengate::getFASEDEffectiveEdge(circuit, key);
  auto flight = edge ? edge.getAs<IntegerAttr>("maxFlight") : IntegerAttr();
  if (!flight || isa<BoolAttr>(flight) || flight.getValue().getBitWidth() > 64 || flight.getInt() <= 0)
    return reject("FASED response errors require a positive retained maxFlight constructor");
  auto *ctx = circuit.getContext(); OpBuilder b(ctx);
  auto uint = [&](unsigned width) { return UIntType::get(ctx, width, false); };
  auto bit = uint(1);
  auto token = [&](FIRRTLBaseType payload) {
    return BundleType::get(ctx, {{b.getStringAttr("ready"), true, bit},
        {b.getStringAttr("valid"), false, bit}, {b.getStringAttr("bits"), false, payload}});
  };
  auto payload = [&](std::initializer_list<std::pair<llvm::StringRef, unsigned>> fields) {
    SmallVector<BundleType::BundleElement> elements;
    for (auto [name, width] : fields) elements.push_back({b.getStringAttr(name), false, uint(width)});
    return BundleType::get(ctx, elements);
  };
  auto readType = token(payload({{"user",1},{"id",geometry.idBits},{"last",1},{"data",geometry.dataBits},{"resp",2}}));
  auto writeType = token(payload({{"user",1},{"id",geometry.idBits},{"resp",2}}));
  std::optional<unsigned> clock, reset, readResponse, writeResponse;
  for (auto [i, port] : llvm::enumerate(inner.getPorts())) {
    if (port.name == modelName(controlName)) return reject("FASED response error MCR port already exists");
    if (port.name == "hostClock" && isa<ClockType>(port.type) && port.direction == Direction::In) clock = i;
    if (port.name == "hostReset" && port.type == bit && port.direction == Direction::In) reset = i;
    if (port.name == modelName("fased_host_read_response") && port.type == readType && port.direction == Direction::In) readResponse = i;
    if (port.name == modelName("fased_host_write_response") && port.type == writeType && port.direction == Direction::In) writeResponse = i;
  }
  if (!clock || !reset || !readResponse || !writeResponse)
    return reject("FASED response errors need host clock/reset and exact host response bundles");
  bool used = false;
  circuit.walk([&](InstanceOp i) { used |= i.getModuleName() == inner.getName(); });
  if (used) return reject("FASED response errors need an uninstantiated top");

  indices[0] = *clock; indices[1] = *reset;
  indices[2] = *readResponse; indices[3] = *writeResponse;
  return success();
}
} // namespace

LogicalResult goldengate::materializeFASEDResponseErrors(CircuitOp circuit,
    FModuleOp &result, std::string &error) {
  for (auto module : circuit.getOps<FModuleLike>())
    if (module.getName() == bankName) {
      error = "FASED response errors module already exists";
      return failure();
    }
  auto *ctx = circuit.getContext(); OpBuilder b(ctx); auto loc = circuit.getLoc();
  auto uint = [&](unsigned width) { return UIntType::get(ctx, width, false); };
  auto bit = uint(1); auto bankPorts = responseErrorPorts(ctx);
  // Local lanes 0/1 retain global words 19/20 (76/80 bytes).
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto bank = b.create<FModuleOp>(loc, b.getStringAttr(bankName),
      ConventionAttr::get(ctx, Convention::Internal), bankPorts);
  SmallVector<Attribute> registers;
  for (auto [name, offset] : {std::pair<llvm::StringRef, unsigned>{"rrespError",76}, {"brespError",80}})
    registers.push_back(b.getDictionaryAttr({
      b.getNamedAttr("name", b.getStringAttr(name)),
      b.getNamedAttr("offset", b.getI32IntegerAttr(offset)),
      b.getNamedAttr("readable", b.getBoolAttr(true)),
      b.getNamedAttr("writeable", b.getBoolAttr(false))}));
  bank->setAttr("goldengate.mmioRegisters", b.getArrayAttr(registers));
  b.setInsertionPointToStart(bank.getBodyBlock());
  auto arg = [&](unsigned i) { return bank.getBodyBlock()->getArgument(i); };
  auto field = [&](Value v, llvm::StringRef n) -> Value { return b.create<SubfieldOp>(loc, v, n); };
  auto slot = [&](llvm::StringRef group, unsigned i) -> Value {
    return b.create<SubindexOp>(loc, field(arg(8), group), i);
  };
  auto connect = [&](Value dest, Value src) { b.create<StrictConnectOp>(loc, dest, src); };
  Value one = b.create<ConstantOp>(loc, bit, APInt(1, 1));
  Value zero = b.create<ConstantOp>(loc, uint(2), APInt(2, 0));
  Value enabled = b.create<NotPrimOp>(loc, arg(1));
  for (unsigned i = 0; i < 2; ++i) {
    auto name = i ? "brespError" : "rrespError";
    Value reg = b.create<RegResetOp>(loc, uint(2), arg(0), arg(1), zero, name).getResult();
    Value fire = b.create<AndPrimOp>(loc, arg(2 + 2*i), arg(3 + 2*i));
    Value errorCode = b.create<NEQPrimOp>(loc, arg(6 + i), zero);
    Value capture = b.create<AndPrimOp>(loc, fire, errorCode);
    // Preserve the executable SFC oracle: B errors also capture R bits.resp.
    connect(reg, b.create<MuxPrimOp>(loc, capture, arg(6), reg));
    Value write = slot("write", i), read = slot("read", i);
    connect(field(read, "bits"), b.create<PadPrimOp>(loc, reg, 32));
    connect(field(read, "valid"), one); connect(field(write, "ready"), one);
    // MCRIO.bindReg's assertions are nonfatal $fwrite diagnostics in the
    // recorded SFC host RTL. A FIRRTL AssertOp lowers to a fatal assertion,
    // changing behavior on an illegal write (and hiding the second lane's
    // diagnostic when both lanes are written). Preserve the emitted policy
    // with an ordinary FIRRTL print; the backend handles simulation guards.
    Value violation = b.create<AndPrimOp>(loc, enabled, field(write, "valid"));
    b.create<PrintFOp>(loc, arg(0), violation,
        std::string("Assertion failed: Register ") + name + " is read only\n",
        ValueRange{}, "");
  }

  result = bank;
  return success();
}

static LogicalResult attachFASEDResponseErrorsOne(CircuitOp circuit,
    FModuleOp bank,const goldengate::FASEDModelStage &stage,std::string &error) {
  auto modelName=[&](llvm::StringRef name){return stage.name(name);};
  FModuleOp inner; unsigned indices[4];
  if (failed(attachmentTop(circuit,stage,inner,indices,error))) return failure();
  auto reject = [&](llvm::StringRef why) { error = why.str(); return failure(); };
  if (!bank || (bank->getParentOp()!=circuit.getOperation() && !stage.validateOnly) || bank.getName() != modelName(bankName))
    return reject("FASED response-error attachment requires its materialized bank in this circuit");
  auto *ctx = circuit.getContext(); OpBuilder b(ctx); auto loc = circuit.getLoc();
  auto expected = responseErrorPorts(ctx); auto actual = bank.getPorts();
  if (actual.size() != expected.size()) return reject("FASED response-error bank needs exactly nine ports");
  for (auto [i, port] : llvm::enumerate(actual))
    if (port.name != expected[i].name || port.type != expected[i].type ||
        port.direction != expected[i].direction)
      return reject("FASED response-error bank ports differ from the host clock/reset/response handshake/two-word MCR boundary");
  bool used = false;
  circuit.walk([&](InstanceOp i) { used |= i.getModuleName() == bank.getName(); });
  if (used) return reject("FASED response-error attachment requires an uninstantiated bank");
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  auto mcr = expected[8].type;
  std::optional<unsigned> clock = indices[0], reset = indices[1],
      readResponse = indices[2], writeResponse = indices[3];
  auto field = [&](Value v, llvm::StringRef n) -> Value { return b.create<SubfieldOp>(loc, v, n); };
  auto connect = [&](Value dest, Value src) { b.create<StrictConnectOp>(loc, dest, src); };

  SmallVector<PortInfo> ports; SmallVector<unsigned> copied;
  for (auto [i, port] : llvm::enumerate(inner.getPorts())) {
    copied.push_back(i); ports.push_back(port);
  }
  ports.push_back({b.getStringAttr(modelName(controlName)), mcr, Direction::Out});
  if(stage.validateOnly)return success();
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper = b.create<FModuleOp>(loc, b.getStringAttr(llvm::StringRef(stage.wrapper)), inner.getConventionAttr(), ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim = b.create<InstanceOp>(loc, inner, "sim"), mmio = b.create<InstanceOp>(loc, bank, "responseErrors");
  auto outer = [&](unsigned i) { return wrapper.getBodyBlock()->getArgument(llvm::find(copied, i) - copied.begin()); };
  for (auto [j, i] : llvm::enumerate(copied)) {
    auto port = inner.getPortDirection(i); Value external = wrapper.getBodyBlock()->getArgument(j);
    b.create<ConnectOp>(loc, port == Direction::In ? sim.getResult(i) : external,
                             port == Direction::In ? external : sim.getResult(i));
  }
  connect(mmio.getResult(0), outer(*clock)); connect(mmio.getResult(1), outer(*reset));
  for (auto [response, valid, ready, resp] : {
      std::tuple<unsigned,unsigned,unsigned,unsigned>{*readResponse,2,3,6},
      {*writeResponse,4,5,7}}) {
    connect(mmio.getResult(valid), field(outer(response), "valid"));
    connect(mmio.getResult(ready), field(sim.getResult(response), "ready"));
    connect(mmio.getResult(resp), field(field(outer(response), "bits"), "resp"));
  }
  b.create<ConnectOp>(loc, wrapper.getBodyBlock()->getArguments().back(), mmio.getResult(8));

  std::string oldPrefix = "~" + circuit.getName().str(), newPrefix = "~" + llvm::StringRef(stage.wrapper).str();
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
          suffix.replace(0, modulePrefix.size(), "|" + llvm::StringRef(stage.wrapper).str() + ">"); break;
        }
      }
      return b.getStringAttr(newPrefix + suffix);
    }
    if (auto arr = dyn_cast<ArrayAttr>(a)) { SmallVector<Attribute> vs; for (auto v : arr) vs.push_back(retarget(v)); return b.getArrayAttr(vs); }
    if (auto d = dyn_cast<DictionaryAttr>(a)) { NamedAttrList vs; for (auto v : d) vs.set(v.getName(), retarget(v.getValue())); return vs.getDictionary(ctx); }
    return a;
  };
  circuit->setAttr("rawAnnotations", retarget(raw)); circuit.setName(llvm::StringRef(stage.wrapper));
  return success();
}

LogicalResult goldengate::attachFASEDResponseErrors(CircuitOp circuit,FModuleOp bank,std::string &error) {
  return runFASEDBankStage(circuit,bank,bankName,"FASEDFunctionalModelRegisterWrapper","FASEDResponseErrorsWrapper",attachFASEDResponseErrorsOne,error);
}
LogicalResult goldengate::addFASEDResponseErrors(CircuitOp circuit,std::string &error) {
  return runFASEDBankStage(circuit,FModuleOp(),bankName,"FASEDFunctionalModelRegisterWrapper","FASEDResponseErrorsWrapper",attachFASEDResponseErrorsOne,error,materializeFASEDResponseErrors);
}
