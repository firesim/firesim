// See LICENSE for license details.
// Oracle: firechip/goldengateimplementations/CospikeBridge.scala.
#include "goldengate/CospikeTokenEngine.h"
#include "goldengate/CospikeConfig.h"
#include "llvm/Support/MathExtras.h"
#include "mlir/IR/Builders.h"
#include <algorithm>
using namespace mlir;
using namespace circt::firrtl;

LogicalResult goldengate::buildCospikeTokenEngine(MLIRContext &context,
    Location loc, DictionaryAttr constructor, llvm::StringRef name,
    OwningOpRef<FModuleOp> &result, std::string &error) {
  CospikeConfig config;
  if (name.empty() || name.contains('\0') || !config.parse(constructor)) {
    error = "Cospike token engine needs a name and a source-compatible stream layout";
    return failure();
  }
  OpBuilder b(&context);
  auto uint = [&](unsigned w) { return UIntType::get(&context, w, false); };
  auto bit = uint(1);
  auto string = [&](llvm::StringRef n) { return b.getStringAttr(n); };
  SmallVector<BundleType::BundleElement> payload;
  for (unsigned n = 0; n < config.names.size(); ++n)
    payload.push_back({string(config.names[n]), false, uint(config.widths[n])});
  auto toHost = BundleType::get(&context, {{string("hReady"), true, bit}, {string("hValid"), false, bit}});
  auto fromHost = BundleType::get(&context, {{string("hReady"), false, bit}, {string("hValid"), true, bit}});
  auto hostPort = BundleType::get(&context, {{string("hBits"), false, BundleType::get(&context, payload)},
      {string("toHost"), false, toHost}, {string("fromHost"), false, fromHost}});
  auto stream = BundleType::get(&context, {{string("ready"), true, bit},
      {string("valid"), false, bit}, {string("bits"), false, uint(512)}});
  SmallVector<PortInfo> ports{{string("clock"), ClockType::get(&context), Direction::In},
      {string("reset"), bit, Direction::In}, {string("hPort"), hostPort, Direction::In},
      {string("stream"), stream, Direction::Out}};
  auto engine = b.create<FModuleOp>(loc, string(name), ConventionAttr::get(&context, Convention::Internal), ports);
  engine->setAttr("goldengate.bridgeConstructor", constructor);
  engine->setAttr("goldengate.cospikeBitsPerTrace", b.getI32IntegerAttr(config.bitsPerTrace));
  engine->setAttr("goldengate.cospikeTracesPerBeat", b.getI32IntegerAttr(config.tracesPerBeat));
  b.setInsertionPointToStart(engine.getBodyBlock());
  auto arg = [&](unsigned n) { return engine.getBodyBlock()->getArgument(n); };
  auto constant = [&](unsigned w, uint64_t value) -> Value { return b.create<ConstantOp>(loc, uint(w), APInt(w, value)); };
  auto field = [&](Value value, llvm::StringRef n) -> Value { return b.create<SubfieldOp>(loc, value, n); };
  auto both = [&](Value a, Value c) -> Value { return b.create<AndPrimOp>(loc, a, c); };
  auto either = [&](Value a, Value c) -> Value { return b.create<OrPrimOp>(loc, a, c); };
  auto notv = [&](Value v) -> Value { return b.create<NotPrimOp>(loc, v); };
  auto eq = [&](Value a, Value c) -> Value { return b.create<EQPrimOp>(loc, a, c); };
  auto mux = [&](Value p, Value a, Value c) -> Value { return b.create<MuxPrimOp>(loc, p, a, c); };
  auto cat = [&](Value a, Value c) -> Value { return b.create<CatPrimOp>(loc, a, c); };
  auto pad = [&](Value value, unsigned w) -> Value { return b.create<PadPrimOp>(loc, value, w); };
  auto connect = [&](Value d, Value s) { b.create<StrictConnectOp>(loc, d, s); };
  unsigned counterBits = llvm::Log2_64_Ceil(uint64_t(config.arms) + 1);
  Value counter = b.create<RegResetOp>(loc, uint(counterBits), arg(0), arg(1), constant(counterBits, 0), "counter").getResult();
  Value hb = field(arg(2), "hBits"), th = field(arg(2), "toHost"), fh = field(arg(2), "fromHost");
  SmallVector<Value> records, validArms;
  for (unsigned n = 0; n < config.retireWidth; ++n) {
    auto value = [&](llvm::StringRef f) { return field(hb, CospikeConfig::lane(n, f)); };
    Value valid = both(value("valid"), notv(field(hb, "tiletrace_reset")));
    // Exception and cause remain observable even when the instruction's valid
    // is masked by target reset. Interrupt alone does not make an arm valid.
    Value cause = value("cause");
    Value nonzeroCause = b.create<NEQPrimOp>(loc, cause, constant(config.causeWidth, 0));
    Value anyValid = either(either(valid, value("exception")), nonzeroCause);
    unsigned arm = n / config.tracesPerBeat;
    if (validArms.size() <= arm) validArms.push_back(anyValid);
    else validArms[arm] = either(validArms[arm], anyValid);
    Value pc = value("iaddr");
    if (config.paddedPC > config.iaddrWidth) {
      unsigned extra = config.paddedPC - config.iaddrWidth;
      Value sign = b.create<BitsPrimOp>(loc, pc, config.iaddrWidth - 1, config.iaddrWidth - 1);
      pc = cat(mux(sign, constant(extra, (1u << extra) - 1), constant(extra, 0)), pc);
    }
    Value packet = field(hb, "tiletrace_trace_time");
    packet = cat(pad(valid, 8), packet);
    packet = cat(pc, packet);
    packet = cat(pad(value("insn"), config.paddedInsn), packet);
    packet = cat(pad(value("priv"), 8), packet);
    packet = cat(pad(value("exception"), 8), packet);
    packet = cat(pad(value("interrupt"), 8), packet);
    packet = cat(pad(cause, config.paddedCause), packet);
    if (config.paddedWdata) packet = cat(pad(value("wdata"), config.paddedWdata), packet);
    records.push_back(pad(packet, config.bitsPerTrace));
  }
  SmallVector<Value> beats;
  for (unsigned n = 0; n < records.size(); n += config.tracesPerBeat) {
    Value beat = records[n];
    for (unsigned j = n + 1; j < std::min(n + config.tracesPerBeat, unsigned(records.size())); ++j)
      beat = cat(records[j], beat);
    beats.push_back(pad(beat, 512));
  }
  Value packet = beats.front(), remain = constant(1, 0), suffix = constant(1, 0);
  for (unsigned arm = config.arms; arm--;) {
    Value selected = eq(counter, constant(counterBits, arm));
    suffix = either(validArms[arm], suffix);
    remain = mux(selected, suffix, remain);
    // MuxLookup defaults to the first arm, including unused counter states.
    if (arm) packet = mux(selected, beats[arm], packet);
  }
  Value maybeFire = either(notv(remain), eq(counter, constant(counterBits, config.arms - 1)));
  Value inputValid = field(th, "hValid"), ready = field(arg(3), "ready");
  Value fire = both(both(maybeFire, inputValid), ready);
  Value enqueue = both(both(remain, inputValid), ready);
  Value increment = b.create<BitsPrimOp>(loc, b.create<AddPrimOp>(loc, counter, constant(counterBits, 1)), counterBits - 1, 0);
  connect(counter, mux(fire, constant(counterBits, 0), mux(enqueue, increment, counter)));
  connect(field(arg(3), "bits"), packet);
  connect(field(arg(3), "valid"), both(remain, inputValid));
  connect(field(th, "hReady"), both(maybeFire, ready));
  connect(field(fh, "hValid"), constant(1, 1));
  result = OwningOpRef<FModuleOp>(engine);
  return success();
}
