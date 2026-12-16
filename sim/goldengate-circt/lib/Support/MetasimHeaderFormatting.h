// See LICENSE for license details.
#pragma once
#include "goldengate/MetasimInterfaceHeader.h"
#include "llvm/Support/raw_ostream.h"
#include <map>
#include <optional>
namespace goldengate::detail {
using namespace mlir;
using namespace circt::firrtl;

struct Leaf { unsigned width; bool input; };
using Leaves = std::map<std::string, Leaf>;
inline bool flatten(Type type, std::string path, bool input, Leaves &leaves) {
  if (auto bundle = dyn_cast<BundleType>(type)) {
    for (auto field : bundle.getElements())
      if (!flatten(field.type, path + "." + field.name.getValue().str(),
                   input != field.isFlip, leaves)) return false;
    return true;
  }
  auto uint = dyn_cast<UIntType>(type);
  return uint && uint.getWidth() && *uint.getWidth() > 0 &&
         leaves.emplace(path, Leaf{unsigned(*uint.getWidth()), input}).second;
}
struct AXIConfig { unsigned id, addr, data; };
inline bool analyzeAXI(PortInfo port, bool master, AXIConfig &config) {
  Leaves leaves;
  if (port.direction != (master ? Direction::Out : Direction::In) ||
      !flatten(port.type, "", !master, leaves)) return false;
  auto width = [&](StringRef path, bool input) -> unsigned {
    auto found = leaves.find(path.str());
    return found != leaves.end() && found->second.input == input
               ? found->second.width : 0;
  };
  config = {width(".aw.bits.id", !master),
            width(".aw.bits.addr", !master),
            width(".w.bits.data", !master)};
  if (!config.id || !config.addr || !config.data || config.data % 8 ||
      width(".ar.bits.id", !master) != config.id ||
      width(".b.bits.id", master) != config.id ||
      width(".r.bits.id", master) != config.id ||
      width(".ar.bits.addr", !master) != config.addr ||
      width(".r.bits.data", master) != config.data ||
      width(".w.bits.strb", !master) != config.data / 8) return false;
  for (auto channel : {"aw", "w", "ar", "b", "r"}) {
    bool request = StringRef(channel) == "aw" || StringRef(channel) == "w" ||
                   StringRef(channel) == "ar";
    bool input = request != master;
    if (width((Twine(".") + channel + ".valid").str(), input) != 1 ||
        width((Twine(".") + channel + ".ready").str(), !input) != 1)
      return false;
  }
  return true;
}
inline std::string cString(StringRef text) {
  std::string result = "\"";
  for (unsigned char c : text.bytes()) {
    if (c == '\\' || c == '"') { result += '\\'; result += char(c); }
    else if (c >= 32 && c < 127) result += char(c);
    else { // Three-digit octal prevents an adjacent digit extending the escape.
      result += '\\'; result += char('0' + (c >> 6));
      result += char('0' + ((c >> 3) & 7)); result += char('0' + (c & 7));
    }
  }
  return result + '"';
}

inline MetasimInterfaceHeaders formatMetasimInterfaceHeaders(
    AXIConfig ctrl,AXIConfig memory,std::optional<AXIConfig> cpu,
    std::optional<AXIConfig> fpga,unsigned memories,unsigned qsfpWidth,
    llvm::StringRef targetName) {
  std::string body;
  llvm::raw_string_ostream out(body);
  out << "// Golden Gate-generated Driver Header\n"
         "// Bridge constructor emission is still pending.\n"
         "#ifdef GET_METASIM_INTERFACE_CONFIG\n"
         "static constexpr TargetConfig conf_target{\n.ctrl = ";
  auto printAXI = [&](AXIConfig config) {
    out << "AXI4Config{" << config.id << ", " << config.addr << ", " << config.data << "}";
  };
  printAXI(ctrl); out << ",\n.mem = "; printAXI(memory);
  out << ",\n.mem_num_channels = " << memories << ",\n.cpu_managed = ";
  if (cpu) printAXI(*cpu); else out << "std::nullopt";
  out << ",\n.fpga_managed = ";
  if(fpga) printAXI(*fpga); else out << "std::nullopt";
  out << ",\n.qsfp = FPGATopQSFPConfig{"
      << qsfpWidth << ", 0},\n.target_name = " << cString(targetName)
      << "\n};\n#undef GET_METASIM_INTERFACE_CONFIG\n"
         "#endif // GET_METASIM_INTERFACE_CONFIG\n";
  out.flush();
  // top.sv consumes these same interface widths as Verilog macros. Derive
  // both headers from the validated ports so a fresh metasim build does not
  // depend on collateral left behind by an earlier Scala compiler run.
  std::string guard = "__";
  for (unsigned char ch : targetName.bytes())
    guard += ch >= 'a' && ch <= 'z' ? char(ch - 'a' + 'A') :
             (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ?
             char(ch) : '_';
  guard += "_H";
  std::string verilogBody;
  llvm::raw_string_ostream verilog(verilogBody);
  verilog << "// Golden Gate-generated Verilog Header\n"
             "// Interface widths for MIDAS-level simulation.\n"
          << "`ifndef " << guard << "\n`define " << guard
          << "\n\n// Simulation Constants\n";
  auto printVerilogAXI = [&](StringRef prefix, AXIConfig config) {
    verilog << "`define " << prefix << "_ID_BITS " << config.id << '\n'
            << "`define " << prefix << "_ADDR_BITS " << config.addr << '\n'
            << "`define " << prefix << "_DATA_BITS " << config.data << '\n';
  };
  printVerilogAXI("CTRL", ctrl);
  if (cpu) {
    printVerilogAXI("CPU_MANAGED_AXI4", *cpu);
    verilog << "`define CPU_MANAGED_AXI4_PRESENT 1\n";
  }
  if (fpga) {
    printVerilogAXI("FPGA_MANAGED_AXI4", *fpga);
    verilog << "`define FPGA_MANAGED_AXI4_PRESENT 1\n";
  }
  verilog << "`define QSFP_DATA_BITS " << qsfpWidth << '\n';
  for (unsigned channel = 0; channel < memories; ++channel)
    verilog << "`define MEM_HAS_CHANNEL" << channel << " 1\n";
  printVerilogAXI("MEM", memory);
  verilog << "`endif // " << guard << '\n';
  verilog.flush();
  return {std::move(body),std::move(verilogBody),
      "// Golden Gate-generated Partition Switch Header\n"
      "// This file encodes partition interface widths.\n"};

}
} // namespace goldengate::detail
