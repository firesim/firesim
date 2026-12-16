// See LICENSE for license details.
// Source ABI: CospikeBridgeModule.genHeader and bridges/cospike.h.
#include "goldengate/CospikeHeader.h"
#include "goldengate/CospikeConfig.h"
#include "llvm/Support/raw_ostream.h"
#include <array>
#include <cstdint>
#include <limits>
using namespace mlir;

LogicalResult goldengate::renderCospikeConstructor(DictionaryAttr constructor,
    unsigned widgetIndex, unsigned streamIndex, std::string &snippet,
    std::string &error) {
  auto reject = [&](llvm::StringRef why) { error = why.str(); return failure(); };
  CospikeConfig layout;
  auto cfg = constructor ? constructor.getAs<DictionaryAttr>("cfg") : DictionaryAttr{};
  if (!layout.parse(constructor) || !cfg || widgetIndex > unsigned(std::numeric_limits<int>::max()))
    return reject("Cospike header needs a source-compatible layout, cfg and widget identity");
  auto u32 = [](DictionaryAttr record, llvm::StringRef field, uint64_t &value) {
    auto number = record.getAs<IntegerAttr>(field);
    if (!number || number.getValue().getBitWidth() > 64 ||
        number.getInt() < std::numeric_limits<int32_t>::min() ||
        number.getInt() > std::numeric_limits<int32_t>::max()) return false;
    // These source case-class fields are Scala Ints passed to uint32_t C++
    // parameters. Preserve the source's unsigned conversion for negative Ints.
    value = uint32_t(int32_t(number.getInt())); return true;
  };
  uint64_t hart, pmp, levels, harts;
  if (!u32(constructor, "hartid", hart) || !u32(cfg, "pmpregions", pmp) ||
      !u32(cfg, "maxpglevels", levels) || !u32(cfg, "nharts", harts) ||
      !cfg.getAs<BoolAttr>("has_dtm"))
    return reject("Cospike header needs the original typed hart and Spike configuration fields");
  auto isa=cfg.getAs<StringAttr>("isa"), priv=cfg.getAs<StringAttr>("priv"), bootrom=cfg.getAs<StringAttr>("bootrom");
  if (!isa || !priv || !bootrom) return reject("Cospike header needs ISA, privilege and boot ROM strings");
  std::array<uint64_t,6> memories{};
  const llvm::StringRef fields[]{"mem0_base","mem0_size","mem1_base","mem1_size","mem2_base","mem2_size"};
  for (unsigned i=0;i<6;++i) {
    auto attr=cfg.get(fields[i]);
    // The source case class gives the optional second/third regions zero
    // defaults. Preserve those defaults if a serializer omits their fields.
    if (!attr && i>=2) continue;
    auto value=dyn_cast_or_null<IntegerAttr>(attr);
    if (!value || value.getValue().getBitWidth()>64)
      return reject("Cospike memory fields must fit the original uint64_t driver ABI");
    memories[i]=value.getValue().getZExtValue();
  }
  std::string rendered; llvm::raw_string_ostream out(rendered);
  auto text = [&](StringAttr value) {
    out << '"';
    for (unsigned char ch:value.getValue()) {
      if (ch=='"'||ch=='\\') out << '\\' << char(ch);
      else if (ch>=32&&ch<127) out << char(ch);
      else out << '\\' << char('0'+((ch>>6)&7)) << char('0'+((ch>>3)&7)) << char('0'+(ch&7));
    }
    out << '"';
  };
  out << "\n#ifdef GET_INCLUDES\n#include \"bridges/cospike.h\"\n#endif // GET_INCLUDES\n"
         "#ifdef GET_BRIDGE_CONSTRUCTOR\nregistry.add_widget(new cospike_t(\n  simif,\n  *registry.get_stream_engine(),\n  "
      << widgetIndex << ",\n  args,\n  " << layout.paddedPC << ",\n  " << layout.paddedInsn
      << ",\n  " << layout.paddedCause << ",\n  " << layout.paddedWdata << ",\n  " << layout.retireWidth
      << ",\n  " << layout.bitsPerTrace << ",\n  ";
  text(isa); out << ",\n  "; text(priv); out << ",\n  " << pmp << ",\n  " << levels;
  for (auto value:memories) out << ",\n  " << value << "ULL";
  out << ",\n  " << harts << ",\n  "; text(bootrom);
  out << ",\n  " << hart << ",\n  " << streamIndex << ",\n  6144\n));\n#endif // GET_BRIDGE_CONSTRUCTOR\n";
  out.flush(); snippet=std::move(rendered); return success();
}
