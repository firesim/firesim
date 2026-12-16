// See LICENSE for license details.
#include "goldengate/MetasimInterfaceHeader.h"
#include "goldengate/FPGAManagedTopShell.h"
#include "goldengate/HostMemoryGeometry.h"
#include "MetasimHeaderFormatting.h"
#include "mlir/IR/OwningOpRef.h"
#include "mlir/IR/Verifier.h"
using namespace mlir;
using namespace circt::firrtl;
mlir::LogicalResult goldengate::prepareFPGAManagedMetasimInterfaceHeaders(
    CircuitOp c,StringRef inputBoundary,FModuleOp control,FModuleOp engine,
    StringRef targetName,MetasimInterfaceHeaders &headers,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(!c||!control||control->getParentOfType<CircuitOp>()!=c||
      (engine&&engine->getParentOfType<CircuitOp>()!=c)||inputBoundary.empty()||c.getName()!=inputBoundary)
    return reject("FPGA interface headers require the actual selected boundary, control and engine");
  if(targetName.empty()||targetName.contains('\0'))
    return reject("FPGA interface headers require the nonempty original target name without NUL bytes");
  // Assemble the real native shell on a private copy. This validates complete
  // routing, canonical DMA/memory hardware and actual host identities; it does
  // not manufacture legacy bound phases or infer bus geometry from metadata.
  OwningOpRef<CircuitOp> staged(cast<CircuitOp>(c->clone()));
  auto find=[&](StringRef name){for(auto m:staged->getOps<FModuleOp>())if(m.getName()==name)return m;return FModuleOp{};};
  if(failed(attachFPGAManagedTopShell(*staged,inputBoundary,find(control.getName()),engine?find(engine.getName()):FModuleOp{},error)))return failure();
  if(failed(verify(*staged)))return reject("FPGA interface header shell failed FIRRTL verification");
  auto top=find("FPGATop");HostMemoryPlatformGeometry geometry;bool enabled;
  if(failed(getHostMemoryPlatformGeometry(*staged,geometry,error))||failed(getHostMemoryEnabled(*staged,enabled,error)))return failure();
  detail::AXIConfig ctrl{},memory{geometry.idBits,geometry.addressBits,64},fpga{};
  unsigned controls=0,memories=0,dmas=0;
  for(auto port:top.getPorts()) {
    auto name=port.name.getValue();
    if(name=="clock"||name=="reset")continue;
    detail::AXIConfig config{};
    if(!detail::analyzeAXI(port,name!="ctrl",config))
      return reject("FPGA interface headers require consistent actual AXI widths and directions");
    if(name=="ctrl"){ctrl=config;++controls;}
    else if(name=="fpga_managed_axi4"){fpga=config;++dmas;}
    else if(name.starts_with("mem_")) {
      if(config.id!=memory.id||config.addr!=memory.addr||config.data!=memory.data)
        return reject("FPGA interface headers need identical physical memory channel geometry");
      ++memories;
    } else return reject("FPGA interface headers encountered an unsupported endpoint");
  }
  if(controls!=1||dmas!=unsigned(bool(engine))||memories!=(enabled?geometry.channels:0))
    return reject("FPGA interface headers need the actual complete control, memory and DMA port set");
  auto result=detail::formatMetasimInterfaceHeaders(ctrl,memory,std::nullopt,engine?std::optional<detail::AXIConfig>(fpga):std::nullopt,memories,256,targetName);
  headers=std::move(result);return success();
}
