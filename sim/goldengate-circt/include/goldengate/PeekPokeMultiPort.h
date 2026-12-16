// See LICENSE for license details.
#pragma once
// Shared source-derived layout and canonical multi-channel cycle engine.
// The reset-only path retains its existing definition and ABI.
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include "mlir/IR/Builders.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/Support/MathExtras.h"
#include <climits>
#include <string>

namespace goldengate::detail {
struct PeekPokeField {
  std::string name;
  unsigned width, chunks, word;
  bool input, isSigned;
  circt::firrtl::FIRRTLBaseType type(mlir::MLIRContext *ctx) const {
    if (isSigned) return circt::firrtl::SIntType::get(ctx, width);
    return circt::firrtl::UIntType::get(ctx, width);
  }
};
struct PeekPokeLayout {
  mlir::DictionaryAttr key;
  llvm::SmallVector<PeekPokeField> fields;
  unsigned maximum = 0, words = 0;
};
inline mlir::LogicalResult parsePeekPokeLayout(mlir::DictionaryAttr key,
    PeekPokeLayout &result, std::string &error) {
  using namespace mlir;
  auto reject = [&](llvm::StringRef text) { error = text.str(); return failure(); };
  auto cls = key ? key.getAs<StringAttr>("class") : StringAttr{};
  auto maximum = key ? key.getAs<IntegerAttr>("maxChannelDecoupling") : IntegerAttr{};
  auto inputs = key ? key.getAs<ArrayAttr>("pokes") : ArrayAttr{};
  auto outputs = key ? key.getAs<ArrayAttr>("peeks") : ArrayAttr{};
  if (!cls || cls != "firesim.lib.bridges.PeekPokeKey" || !maximum ||
      maximum.getInt() < 2 || maximum.getInt() > INT_MAX || !inputs || !outputs ||
      inputs.empty() && outputs.empty())
    return reject("PeekPoke needs a typed nonempty constructor and decoupling >= 2");
  PeekPokeLayout layout; layout.key = key; layout.maximum = maximum.getInt();
  llvm::StringSet<> names, registers;
  for (auto name : {"tCycle_0", "tCycle_1", "tCycle_latch", "STEP", "DONE", "PRECISE_PEEKABLE"})
    registers.insert(name);
  uint64_t word = 5;
  for (auto [input, list] : {std::make_pair(true, inputs), std::make_pair(false, outputs)})
    for (auto attr : list) {
      auto field = dyn_cast<DictionaryAttr>(attr);
      auto name = field ? field.getAs<StringAttr>("name") : StringAttr{};
      auto width = field ? field.getAs<IntegerAttr>("fieldWidth") : IntegerAttr{};
      auto type = field ? field.getAs<DictionaryAttr>("tpe") : DictionaryAttr{};
      auto spelling = type ? type.getAs<StringAttr>("typeString") : StringAttr{};
      if (!name || name.getValue().empty() || !names.insert(name.getValue()).second ||
          name.getValue().find_first_of(".[]|>~") != llvm::StringRef::npos ||
          !width || width.getInt() < 1 || width.getInt() > INT_MAX ||
          !spelling || spelling != "UInt" && spelling != "SInt")
        return reject("PeekPoke has a duplicate/invalid name, width or serialized integer type");
      unsigned chunks = (uint64_t(width.getInt()) + 31) / 32;
      if (word + chunks >= unsigned(INT_MAX))
        return reject("PeekPoke register layout exceeds representable MCR size");
      for (unsigned i = 0; i < chunks; ++i)
        if (!registers.insert(name.getValue().str() + "_" + std::to_string(i)).second)
          return reject("PeekPoke channel register collides with another register");
      layout.fields.push_back({name.getValue().str(), unsigned(width.getInt()), chunks,
                               unsigned(word), input, spelling == "SInt"});
      word += chunks;
    }
  layout.words = word + 1;
  result = std::move(layout);
  return success();
}
inline circt::firrtl::BundleType peekPokeToken(mlir::MLIRContext *ctx,
    circt::firrtl::FIRRTLBaseType payload) {
  using namespace circt::firrtl;
  mlir::OpBuilder b(ctx); auto bit = UIntType::get(ctx, 1);
  return BundleType::get(ctx, {{b.getStringAttr("ready"), true, bit},
      {b.getStringAttr("valid"), false, bit}, {b.getStringAttr("bits"), false, payload}});
}
inline circt::firrtl::BundleType peekPokeControl(mlir::MLIRContext *ctx,
    const PeekPokeLayout &layout) {
  using namespace circt::firrtl;
  mlir::OpBuilder b(ctx); auto bit = UIntType::get(ctx, 1);
  llvm::SmallVector<BundleType::BundleElement> inputs, outputs;
  for (auto &field : layout.fields) {
    auto entry = BundleType::get(ctx, {{b.getStringAttr(field.input ? "poke" : "fire"), false, bit},
                                     {b.getStringAttr("value"), false, field.type(ctx)}});
    (field.input ? inputs : outputs).push_back({b.getStringAttr(field.name), false, entry});
  }
  return BundleType::get(ctx, {
      {b.getStringAttr("step"), true, peekPokeToken(ctx, UIntType::get(ctx, 32))},
      {b.getStringAttr("pokes"), true, BundleType::get(ctx, inputs)},
      {b.getStringAttr("peeks"), false, BundleType::get(ctx, outputs)},
      {b.getStringAttr("tCycle"), false, UIntType::get(ctx, 64)},
      {b.getStringAttr("done"), false, bit}, {b.getStringAttr("precisePeekable"), false, bit}});
}
inline circt::firrtl::FModuleOp buildMultiPortPeekPokeEngine(
    circt::firrtl::CircuitOp circuit, const PeekPokeLayout &layout) {
  using namespace mlir;
  using namespace circt::firrtl;
  auto *ctx = circuit.getContext(); OpBuilder b(ctx); auto loc = circuit.getLoc();
  auto uint = [&](unsigned width) { return UIntType::get(ctx, width); };
  auto bit = uint(1);
  llvm::SmallVector<BundleType::BundleElement> channels;
  for (auto &field : layout.fields)
    channels.push_back({b.getStringAttr(field.name), !field.input, peekPokeToken(ctx, field.type(ctx))});
  llvm::SmallVector<PortInfo> ports{
      {b.getStringAttr("clock"), ClockType::get(ctx), Direction::In},
      {b.getStringAttr("reset"), bit, Direction::In},
      {b.getStringAttr("hPort"), BundleType::get(ctx, channels), Direction::Out},
      {b.getStringAttr("control"), peekPokeControl(ctx, layout), Direction::Out}};
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto module = b.create<FModuleOp>(loc, b.getStringAttr("GGPeekPokeCycleEngine"),
      ConventionAttr::get(ctx, Convention::Internal), ports);
  module->setAttr("goldengate.bridgeConstructor", layout.key);
  module->setAttr("goldengate.peekPokeMultiPort", b.getBoolAttr(true));
  b.setInsertionPointToStart(module.getBodyBlock());
  auto arg = [&](unsigned i) { return module.getArgument(i); };
  auto field = [&](Value v, llvm::StringRef name) -> Value { return b.create<SubfieldOp>(loc, v, name); };
  auto connect = [&](Value d, Value s) { b.create<StrictConnectOp>(loc, d, s); };
  auto constant = [&](unsigned w, uint64_t n) -> Value { return b.create<ConstantOp>(loc, uint(w), llvm::APInt(w, n)); };
  auto reg = [&](unsigned w, const std::string &name) -> Value {
    return b.create<RegResetOp>(loc, uint(w), arg(0), arg(1), constant(w, 0), name).getResult();
  };
  auto andv = [&](Value a, Value c) -> Value { return b.create<AndPrimOp>(loc, a, c); };
  auto notv = [&](Value a) -> Value { return b.create<NotPrimOp>(loc, a); };
  auto mux = [&](Value s, Value a, Value c) -> Value { return b.create<MuxPrimOp>(loc, s, a, c); };
  auto truncate = [&](Value v, unsigned w) -> Value { return b.create<BitsPrimOp>(loc, v, w - 1, 0); };
  Value horizon = reg(32, "cycleHorizon"), cycle = reg(64, "tCycle");
  Value advance = b.create<WireOp>(loc, bit, "tCycleAdvancing").getResult();
  Value done = b.create<EQPrimOp>(loc, horizon, constant(32, 0));
  Value allAhead = constant(1, 1), precise = done;
  unsigned countWidth = llvm::Log2_64_Ceil(uint64_t(layout.maximum) + 1);
  for (auto &entry : layout.fields) {
    Value channel = field(arg(2), entry.name);
    Value control = field(field(arg(3), entry.input ? "pokes" : "peeks"), entry.name);
    Value ahead = reg(countWidth, entry.name + "_cyclesAhead");
    Value empty = b.create<EQPrimOp>(loc, ahead, constant(countWidth, 0));
    Value full = b.create<GEQPrimOp>(loc, ahead, constant(countWidth, layout.maximum));
    Value fire;
    if (entry.input) {
      unsigned wordsWidth = llvm::Log2_64_Ceil(uint64_t(entry.chunks) + 1);
      Value words = reg(wordsWidth, entry.name + "_wordsReceived");
      Value viaPoke = b.create<EQPrimOp>(loc, words, constant(wordsWidth, entry.chunks));
      Value within = b.create<LTPrimOp>(loc, ahead, horizon);
      Value valid = b.create<OrPrimOp>(loc, andv(notv(full), within), viaPoke);
      fire = andv(field(channel, "ready"), valid);
      connect(field(channel, "valid"), valid);
      connect(field(channel, "bits"), field(control, "value"));
      Value received = truncate(b.create<AddPrimOp>(loc, words, constant(wordsWidth, 1)), wordsWidth);
      connect(words, mux(field(control, "poke"), received, mux(fire, constant(wordsWidth, 0), words)));
    } else {
      // Chisel + produces the original 32-bit horizon width (not +&).
      Value oneBeyond = truncate(b.create<AddPrimOp>(loc, horizon, constant(32, 1)), 32);
      Value ready = b.create<LTPrimOp>(loc, ahead, oneBeyond);
      fire = andv(ready, field(channel, "valid"));
      connect(field(channel, "ready"), ready);
      connect(field(control, "fire"), fire);
      connect(field(control, "value"), field(channel, "bits"));
      precise = andv(precise, b.create<EQPrimOp>(loc, ahead, constant(countWidth, 1)));
    }
    Value isAhead = b.create<OrPrimOp>(loc, notv(empty), fire);
    allAhead = andv(allAhead, isAhead);
    Value inc = andv(andv(fire, notv(advance)), notv(full));
    Value dec = andv(andv(notv(fire), advance), notv(empty));
    Value increment = truncate(b.create<AddPrimOp>(loc, ahead, constant(countWidth, 1)), countWidth);
    Value decrement = truncate(b.create<SubPrimOp>(loc, ahead, constant(countWidth, 1)), countWidth);
    connect(ahead, mux(inc, increment, mux(dec, decrement, ahead)));
  }
  connect(advance, andv(allAhead, notv(done)));
  Value step = field(arg(3), "step");
  connect(field(step, "ready"), done);
  Value remaining = truncate(b.create<SubPrimOp>(loc, horizon, constant(32, 1)), 32);
  connect(horizon, mux(andv(done, field(step, "valid")), field(step, "bits"), mux(advance, remaining, horizon)));
  connect(cycle, mux(advance, truncate(b.create<AddPrimOp>(loc, cycle, constant(64, 1)), 64), cycle));
  connect(field(arg(3), "tCycle"), cycle);
  connect(field(arg(3), "done"), done);
  connect(field(arg(3), "precisePeekable"), precise);
  return module;
}
} // namespace goldengate::detail
