// See LICENSE for license details.
#pragma once
#include "FIRRTLDriverRoutes.h"
#include "goldengate/FIRRTLModuleEquivalence.h"
#include "goldengate/HostMemoryPort.h"
#include "goldengate/HostMemoryCrossbar.h"
#include "mlir/IR/OwningOpRef.h"
#include "mlir/IR/Verifier.h"
namespace goldengate::detail {
// A selected pre-shell driver can use a real negotiated memory boundary.
// Rebuild its complete adapter and wrapper over the unchanged real predecessor;
// never manufacture FPGATop or inject legacy dispatcher/binding metadata.
inline mlir::LogicalResult validateAllocatedMemoryInterface(CircuitOp c,DriverRoutes &routes,std::string &name,std::string &error) {
  auto final=routes.find("FPGATop");SmallVector<InstanceOp> path,adapterPath;
  if(final&&routes.path(final,path)){name=final.getName().str();return success();}
  if(c.getName()=="GGHostMemoryCrossbarWrapper") {
    auto crossbar=routes.find(c.getName());
    if(!crossbar||!routes.path(crossbar,path)||!path.empty()||!routes.clocks(crossbar)||
        failed(goldengate::validateFASEDHostMemoryCrossbar(c,error)))return failure();
    name=crossbar.getName().str();return success();
  }
  auto boundary=routes.find("GGHostMemoryPlatformWrapper"),adapter=routes.find("GGHostMemoryPortAdapter");
  if(!boundary||!adapter||boundary.getName()!=c.getName()||!routes.path(boundary,path)||!routes.clocks(boundary)||!routes.path(adapter,adapterPath)) {
    error="FPGA LoadMem driver needs a live platform interface or a complete negotiated memory boundary";return failure();
  }
  OwningOpRef<CircuitOp> staged(cast<CircuitOp>(c->clone()));
  auto find=[&](StringRef symbol){for(auto m:staged->getOps<FModuleOp>())if(m.getName()==symbol)return m;return FModuleOp{};};
  auto original=find("GGHostMemoryReadResponseWrapper");
  if(!original){error="FPGA memory boundary has no real response/buffer predecessor";return failure();}
  find(boundary.getName()).erase();find(adapter.getName()).erase();staged->setName(original.getName());
  if(failed(goldengate::specializeHostMemoryPort(*staged,error)))return failure();
  auto expectedBoundary=find(boundary.getName()),expectedAdapter=find(adapter.getName());
  if(failed(verify(*staged))||!expectedBoundary||!expectedAdapter||
      !goldengate::haveEquivalentFIRRTLModuleDefinitions(boundary,expectedBoundary)||
      !goldengate::haveEquivalentFIRRTLModuleDefinitions(adapter,expectedAdapter)) {
    error="FPGA memory interface differs from its complete negotiated adapter/wrapper";return failure();
  }
  name=boundary.getName().str();return success();
}
} // namespace goldengate::detail
