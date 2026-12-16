// See LICENSE for license details.
// Oracle: FPGATopImp.genHeader and SimulationMapping.generateHeaderAnnos.
// All widths come from FIRRTL types; the original circuit name is supplied
// before wrapping changes its identity. Validate before changing annotations.
#include "goldengate/MetasimInterfaceHeader.h"
#include "MetasimHeaderFormatting.h"
#include "goldengate/AnnotationClasses.h"
#include "mlir/IR/Builders.h"
#include "llvm/Support/raw_ostream.h"
#include <map>
#include "goldengate/F1Shim.h"
#include "goldengate/PlatformGeometry.h"
#include "goldengate/HostMemoryGeometry.h"

using namespace mlir;
using namespace circt::firrtl;
namespace {
using goldengate::detail::Leaf;
using goldengate::detail::Leaves;
using goldengate::detail::flatten;
using goldengate::detail::AXIConfig;
using goldengate::detail::analyzeAXI;
} // namespace

LogicalResult goldengate::prepareMetasimInterfaceHeader(
    CircuitOp circuit, StringRef targetName, std::string &error, bool isF2) {
  bool hasQSFP;
  if (failed(getPlatformHasQSFP(circuit, isF2, hasQSFP, error))) return failure();
  bool hasPCIM;
  if (failed(getPlatformHasPCIM(circuit, isF2, hasPCIM, error))) return failure();
  HostMemoryPlatformGeometry memoryGeometry;
  if(failed(getHostMemoryPlatformGeometry(circuit,memoryGeometry,error)))return failure();
  auto reject = [&](StringRef why) { error = why.str(); return failure(); };
  bool hasMemory;
  if(failed(getHostMemoryEnabled(circuit,hasMemory,error)))return failure();
  unsigned logicalChannels=hasMemory?memoryGeometry.channels:0;
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!raw || targetName.empty() || targetName.contains('\0'))
    return reject("metasim header requires retained annotations and original target name");
  FModuleOp top, shim;
  for (auto module : circuit.getOps<FModuleOp>()) {
    if (module.getName() == "FPGATop") top = module;
    if (module.getName() == "F1Shim") shim = module;
  }
  if (circuit.getName() != "F1Shim" || !top || !shim ||
      (top.getNumPorts() != logicalChannels+4 && top.getNumPorts() != logicalChannels+3))
    return reject("metasim header requires the F1Shim/FPGATop boundary");
  AXIConfig ctrl{}, memory{}, cpu{};
  unsigned clocks = 0, resets = 0, controls = 0, memories = 0, cpus = 0;
  for (auto port : top.getPorts()) {
    auto name = port.name.getValue();
    if (name == "clock") {
      if (port.direction != Direction::In || !isa<ClockType>(port.type))
        return reject("invalid metasim host clock");
      ++clocks;
    } else if (name == "reset") {
      auto uint = dyn_cast<UIntType>(port.type);
      if (port.direction != Direction::In || !uint || uint.getWidth() != 1)
        return reject("invalid metasim host reset");
      ++resets;
    } else if (name == "ctrl" || name.starts_with("mem_") || name == "cpu_managed_axi4") {
      bool master = name.starts_with("mem_");
      if(master) {
        unsigned index;if(name.drop_front(4).getAsInteger(10,index)||index>=logicalChannels||name!="mem_"+std::to_string(index))
          return reject("invalid metasim memory channel index");
      }
      auto &config = master ? memory : name == "ctrl" ? ctrl : cpu;
      if (!analyzeAXI(port, master, config))
        return reject("inconsistent metasim AXI4 widths or directions");
      if(master&&circuit->hasAttr("goldengate.hostMemoryChannels")&&
          (config.id!=memoryGeometry.idBits||config.addr!=memoryGeometry.addressBits||config.data!=64))
        return reject("metasim physical memory channel differs from platform geometry");
      if (master) ++memories; else if (name == "ctrl") ++controls; else ++cpus;
    } else return reject("metasim header has not ported additional memory, FPGA-managed or QSFP endpoints");
  }
  if (clocks != 1 || resets != 1 || controls != 1 || memories != logicalChannels || cpus > 1)
    return reject("metasim header requires unique clock/reset/control/memory/CPU ports");
  if(!hasMemory||circuit->hasAttr("goldengate.hostMemoryChannels")) {
    unsigned physical=0;Type channel;
    if(!hasMemory)channel=getHostMemoryChannelType(circuit.getContext(),memoryGeometry);
    for(auto p:top.getPorts())if(p.name=="mem_0")channel=p.type;
    for(auto p:shim.getPorts())if(p.name=="io_slave") {
      auto vector=dyn_cast<FVectorType>(p.type);
      if(p.direction!=Direction::Out||!vector||vector.getNumElements()!=memoryGeometry.channels||vector.getElementType()!=channel)
        return reject("metasim physical memory vector differs from FPGATop channels");
      ++physical;
    }
    if(physical!=1)return reject("metasim requires the selected physical memory vector");
  }
  // F1Shim exposes two physical QSFP lanes even when FPGATop has zero target
  // endpoints. Their payload width supplies FPGATopQSFPBitWidth, not the count.
  unsigned qsfpWidth = 0, qsfpPorts = 0;
  for (auto port : shim.getPorts()) {
    auto name = port.name.getValue();
    if(!hasQSFP && name.starts_with("io_qsfp"))
      return reject("platform with disabled physical QSFP must not expose QSFP ports");
    if (name != "io_qsfp_tx" && name != "io_qsfp_rx") continue;
    auto vector = dyn_cast<FVectorType>(port.type);
    if (!vector || vector.getNumElements() != 2)
      return reject("invalid U250 physical QSFP vector");
    Leaves leaves;
    bool input = name == "io_qsfp_rx";
    if (port.direction != (input ? Direction::In : Direction::Out) ||
        !flatten(vector.getElementType(), "", input, leaves) || leaves.size() != 3)
      return reject("invalid U250 physical QSFP handshake");
    auto bits = leaves.find(".bits"), valid = leaves.find(".valid"), ready = leaves.find(".ready");
    if (bits == leaves.end() || valid == leaves.end() || ready == leaves.end() ||
        bits->second.input != input || valid->second.input != input ||
        ready->second.input == input || valid->second.width != 1 || ready->second.width != 1 ||
        (qsfpWidth && qsfpWidth != bits->second.width))
      return reject("inconsistent physical QSFP payload width or direction");
    qsfpWidth = bits->second.width; ++qsfpPorts;
  }
  unsigned pcimPorts = 0;
  for (auto port : shim.getPorts()) {
    if (port.name.getValue() != "io_pcim") continue;
    AXIConfig pcim{};
    if (!analyzeAXI(port, true, pcim) || pcim.id != 6 ||
        pcim.addr != 64 || pcim.data != 512)
      return reject("invalid physical PCIM geometry");
    ++pcimPorts;
  }
  if (pcimPorts != unsigned(hasPCIM))
    return reject("physical PCIM presence differs from platform configuration");
  if (isF2) {
    if (qsfpPorts) return reject("F2 must not expose physical QSFP ports");
    // FPGATopQSFPBitWidth retains its default even with no physical ports.
    qsfpWidth = 256;
  } else if (hasQSFP && qsfpPorts != 2)
    return reject("missing physical QSFP width for metasim header");
  else if (!hasQSFP) qsfpWidth = 256;
  for (auto annotation : raw) {
    auto dict = dyn_cast<DictionaryAttr>(annotation);
    auto cls = dict ? dict.getAs<StringAttr>("class") : StringAttr();
    if (!cls) return reject("malformed retained header annotation");
    if (cls.getValue() == AnnotationClasses::OutputFile) {
      auto suffix = dict.getAs<StringAttr>("fileSuffix");
      if (suffix && (suffix.getValue() == ".const.h" ||
                     suffix.getValue() == ".const.vh" ||
                     suffix.getValue() == ".partition.const.h"))
        return reject("metasim header output already exists");
    }
  }
  if(!hasMemory)memory={memoryGeometry.idBits,memoryGeometry.addressBits,64};
  auto headers=detail::formatMetasimInterfaceHeaders(ctrl,memory,
      cpus?std::optional<AXIConfig>(cpu):std::nullopt,std::nullopt,
      memories,qsfpWidth,targetName);
  OpBuilder builder(circuit.getContext());
  SmallVector<Attribute> annotations(raw.begin(), raw.end());
  // The supported physical boundary is unpartitioned (five FPGATop ports).
  // SimulationMapping still emits this header when no widget contributes
  // partition constants. Never depend on a stale Scala-generated sidecar.
  annotations.push_back(builder.getDictionaryAttr({
      builder.getNamedAttr("class", builder.getStringAttr(AnnotationClasses::OutputFile)),
      builder.getNamedAttr("fileSuffix", builder.getStringAttr(".partition.const.h")),
      builder.getNamedAttr("body", builder.getStringAttr(headers.partition))}));
  annotations.push_back(builder.getDictionaryAttr({
      builder.getNamedAttr("class", builder.getStringAttr(AnnotationClasses::OutputFile)),
      builder.getNamedAttr("fileSuffix", builder.getStringAttr(".const.vh")),
      builder.getNamedAttr("body", builder.getStringAttr(headers.verilog))}));
  annotations.push_back(builder.getDictionaryAttr({
      builder.getNamedAttr("class", builder.getStringAttr(AnnotationClasses::OutputFile)),
      builder.getNamedAttr("fileSuffix", builder.getStringAttr(".const.h")),
      builder.getNamedAttr("body", builder.getStringAttr(headers.driver))}));
  circuit->setAttr("rawAnnotations", builder.getArrayAttr(annotations));
  return success();
}
