// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include "mlir/IR/Builders.h"
#include "llvm/Support/MathExtras.h"
namespace goldengate::detail {
// Complete Lib.scala MCRFile implementation. Callers validate register count
// and address/ID geometry. Zero-word widgets retain the source empty-Vec
// invalid observations; they still have a real control endpoint.
inline circt::firrtl::FModuleOp buildRegisterBankAXIAdapter(
    circt::firrtl::CircuitOp circuit,unsigned bankWords,unsigned addressBits,
    unsigned idBits,llvm::StringRef adapterName) {
  using namespace mlir;using namespace circt::firrtl;
  auto *ctx=circuit.getContext();OpBuilder b(ctx);auto loc=circuit.getLoc();
  unsigned indexBits=bankWords ? llvm::Log2_64_Ceil(bankWords) : 0;
  auto uint=[&](unsigned width){return UIntType::get(ctx,width,false);};auto bit=uint(1);
  auto bundle=[&](std::initializer_list<BundleType::BundleElement> fields){return BundleType::get(ctx,fields);};
  auto token=[&](FIRRTLBaseType payload){return bundle({{b.getStringAttr("ready"),true,bit},
    {b.getStringAttr("valid"),false,bit},{b.getStringAttr("bits"),false,payload}});};
  auto words=FVectorType::get(token(uint(32)),bankWords);
  auto mcrType=bundle({{b.getStringAttr("read"),false,words},{b.getStringAttr("write"),true,words},
    {b.getStringAttr("wstrb"),true,uint(4)}});
  // Nasti.scala field widths and flips, including unused request metadata.
  auto address = bundle({{b.getStringAttr("addr"), false, uint(addressBits)},
      {b.getStringAttr("len"), false, uint(8)}, {b.getStringAttr("size"), false, uint(3)},
      {b.getStringAttr("burst"), false, uint(2)}, {b.getStringAttr("lock"), false, bit},
      {b.getStringAttr("cache"), false, uint(4)}, {b.getStringAttr("prot"), false, uint(3)},
      {b.getStringAttr("qos"), false, uint(4)}, {b.getStringAttr("region"), false, uint(4)},
      {b.getStringAttr("id"), false, uint(idBits)}, {b.getStringAttr("user"), false, bit}});
  auto writeData = bundle({{b.getStringAttr("data"), false, uint(32)},
      {b.getStringAttr("last"), false, bit}, {b.getStringAttr("id"), false, uint(idBits)},
      {b.getStringAttr("strb"), false, uint(4)}, {b.getStringAttr("user"), false, bit}});
  auto response = bundle({{b.getStringAttr("resp"), false, uint(2)},
      {b.getStringAttr("id"), false, uint(idBits)}, {b.getStringAttr("user"), false, bit}});
  auto readData = bundle({{b.getStringAttr("resp"), false, uint(2)},
      {b.getStringAttr("data"), false, uint(32)}, {b.getStringAttr("last"), false, bit},
      {b.getStringAttr("id"), false, uint(idBits)}, {b.getStringAttr("user"), false, bit}});
  auto nastiType = bundle({{b.getStringAttr("aw"), false, token(address)},
      {b.getStringAttr("w"), false, token(writeData)}, {b.getStringAttr("b"), true, token(response)},
      {b.getStringAttr("ar"), false, token(address)}, {b.getStringAttr("r"), true, token(readData)}});
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  SmallVector<PortInfo> adapterPorts{
      {b.getStringAttr("clock"), ClockType::get(ctx), Direction::In},
      {b.getStringAttr("reset"), bit, Direction::In},
      {b.getStringAttr("nasti"), nastiType, Direction::In},
      {b.getStringAttr("mcr"), mcrType, Direction::In}};
  auto adapter = b.create<FModuleOp>(loc, b.getStringAttr(adapterName),
      ConventionAttr::get(ctx, Convention::Internal), adapterPorts);
  b.setInsertionPointToStart(adapter.getBodyBlock());
  auto arg = [&](unsigned i) { return adapter.getBodyBlock()->getArgument(i); };
  auto field = [&](Value v, llvm::StringRef n) -> Value { return b.create<SubfieldOp>(loc, v, n); };
  auto constant = [&](unsigned w, uint64_t n) -> Value { return b.create<ConstantOp>(loc, uint(w), APInt(w, n)); };
  auto and2 = [&](Value a, Value c) -> Value { return b.create<AndPrimOp>(loc, a, c); };
  auto not1 = [&](Value a) -> Value { return b.create<NotPrimOp>(loc, a); };
  auto mux = [&](Value s, Value a, Value c) -> Value { return b.create<MuxPrimOp>(loc, s, a, c); };
  auto connect = [&](Value dest, Value src) { b.create<StrictConnectOp>(loc, dest, src); };
  Value zero = constant(1, 0), one = constant(1, 1);
  auto flag = [&](llvm::StringRef name) -> Value { return b.create<RegResetOp>(loc, bit, arg(0), arg(1), zero, name).getResult(); };
  Value arFired = flag("arFired"), awFired = flag("awFired"), wFired = flag("wFired"), committed = flag("wCommited");
  auto reg = [&](unsigned w, llvm::StringRef n) -> Value { return b.create<RegOp>(loc, uint(w), arg(0), n).getResult(); };
  Value bId = reg(idBits, "bId"), rId = reg(idBits, "rId"), data = reg(32, "wData");
  // A singleton Vec has no address decode. Avoid UInt<0> registers and
  // backwards slices; every address aliases its sole word as in MCRFile_10.
  Value wIndex, rIndex;
  if (indexBits) {
    wIndex = reg(indexBits, "wIndex"); rIndex = reg(indexBits, "rIndex");
  }
  Value aw = field(arg(2), "aw"), w = field(arg(2), "w"), ar = field(arg(2), "ar"),
        responseB = field(arg(2), "b"), responseR = field(arg(2), "r");
  connect(field(aw, "ready"), not1(awFired));
  connect(field(w, "ready"), not1(wFired));
  connect(field(ar, "ready"), not1(arFired));
  auto fire = [&](Value v) { return and2(field(v, "ready"), field(v, "valid")); };
  Value awFire = fire(aw), wFire = fire(w), arFire = fire(ar);
  auto capture = [&](Value r, Value enable, Value next) { connect(r, mux(enable, next, r)); };
  auto payload = [&](Value v, llvm::StringRef n) { return field(field(v, "bits"), n); };
  capture(bId, awFire, payload(aw, "id")); capture(rId, arFire, payload(ar, "id"));
  capture(data, wFire, payload(w, "data"));
  // Local register decode deliberately aliases high address bits, as MCRFile.
  if (indexBits) {
    capture(wIndex, awFire, b.create<BitsPrimOp>(loc, payload(aw, "addr"), indexBits + 1, 2));
    capture(rIndex, arFire, b.create<BitsPrimOp>(loc, payload(ar, "addr"), indexBits + 1, 2));
  }
  for (Value request : {aw, ar}) {
    Value equalZero = b.create<EQPrimOp>(loc, payload(request, "len"), constant(8, 0));
    b.create<AssertOp>(loc, arg(0), equalZero, and2(fire(request), not1(arg(1))),
        "MCRFile only supports single beat transactions", ValueRange{}, "");
  }
  Value writeValid = and2(and2(awFired, wFired), not1(committed));
  // Reads from an empty source Vec are invalid, including the write handshake
  // observation. Preserve those invalids rather than fabricating registers or
  // acknowledging transactions to the empty widget. The source's captured
  // request flags, IDs, burst assertions and readiness remain implemented.
  Value readBits, readValid, writeFire = zero;
  if (!bankWords) {
    readBits = b.create<InvalidValueOp>(loc, uint(32));
    readValid = b.create<InvalidValueOp>(loc, bit);
    writeFire = b.create<InvalidValueOp>(loc, bit);
  }
  auto slot = [&](llvm::StringRef group, unsigned i) -> Value { return b.create<SubindexOp>(loc, field(arg(3), group), i); };
  for (unsigned i = 0; i < bankWords; ++i) {
    Value selectedW = one, selectedR = one;
    if (indexBits) {
      selectedW = b.create<EQPrimOp>(loc, wIndex, constant(indexBits, i));
      selectedR = b.create<EQPrimOp>(loc, rIndex, constant(indexBits, i));
    }
    Value wr = slot("write", i), rd = slot("read", i);
    Value valid = and2(selectedW, writeValid);
    connect(field(wr, "valid"), valid); connect(field(wr, "bits"), data);
    writeFire = b.create<OrPrimOp>(loc, writeFire, and2(valid, field(wr, "ready")));
    connect(field(rd, "ready"), and2(and2(selectedR, arFired), field(responseR, "ready")));
    // SFC dynamic Vec read lowering defaults to lane zero for out-of-range
    // indices in non-power-of-two banks (e.g. six-word ClockBridge).
    readBits = i ? mux(selectedR, field(rd, "bits"), readBits) : field(rd, "bits");
    readValid = i ? mux(selectedR, field(rd, "valid"), readValid) : field(rd, "valid");
  }
  connect(field(arg(3), "wstrb"), constant(4, 0));
  connect(field(responseR, "valid"), and2(arFired, readValid));
  connect(payload(responseR, "data"), readBits); connect(payload(responseR, "id"), rId);
  connect(payload(responseR, "resp"), constant(2, 0)); connect(payload(responseR, "last"), one);
  connect(payload(responseR, "user"), zero);
  connect(field(responseB, "valid"), and2(and2(awFired, wFired), committed));
  connect(payload(responseB, "id"), bId); connect(payload(responseB, "resp"), constant(2, 0));
  connect(payload(responseB, "user"), zero);
  Value bFire = fire(responseB), rFire = fire(responseR);
  auto setThenClear = [&](Value state, Value set, Value clear) { connect(state, mux(clear, zero, mux(set, one, state))); };
  setThenClear(arFired, arFire, rFire); setThenClear(awFired, awFire, bFire);
  setThenClear(wFired, wFire, bFire);
  // Scala connects commit after clearing on B.fire: preserve that priority.
  connect(committed, mux(writeFire, one, mux(bFire, zero, committed)));

  return adapter;
}
} // namespace goldengate::detail
