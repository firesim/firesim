// See LICENSE for license details.
#pragma once
#include "goldengate/FASEDModels.h"
#include "goldengate/FASEDGeometry.h"
#include <set>
namespace goldengate {
// Stage-local names have stable storage while a builder runs. The final wrapper
// keeps the legacy stage name; intermediate wrappers identify the model index.
struct FASEDModelStage {
  unsigned index, count;
  bool selected, validateOnly;
  std::string predecessor, wrapperBase, wrapper;
  FASEDModelStage(unsigned index,unsigned count,bool selected,bool validateOnly,
      llvm::StringRef before,llvm::StringRef after)
      :index(index),count(count),selected(selected),validateOnly(validateOnly),
       predecessor("GG"+std::string(selected?"SelectedPrint":"")+before.str()),
       wrapperBase("GG"+std::string(selected?"SelectedPrint":"")+after.str()),
       wrapper(index+1==count?wrapperBase:wrapperBase+"_"+std::to_string(index)) {}
  bool accepts(circt::firrtl::CircuitOp c) const {
    return c.getName()==(index && !validateOnly?wrapperBase+"_"+std::to_string(index-1):predecessor);
  }
  std::string name(llvm::StringRef base) const {
    auto dot=base.find('.');
    return indexedFASEDName(base.take_front(dot),index)+(dot==llvm::StringRef::npos?"":base.drop_front(dot).str());
  }
  std::string modelWrapper(llvm::StringRef stem) const {
    std::string base="GG"+std::string(selected?"SelectedPrint":"")+stem.str();
    return index+1==count?base:base+"_"+std::to_string(index);
  }
  FASEDGeometry geometry(circt::firrtl::CircuitOp c) const {
    for(auto module:c.getOps<circt::firrtl::FModuleOp>())
      if(module.getName()==name("GGFASEDTokenEngine"))
        return getFASEDGeometryFromConstructor(module->getAttrOfType<mlir::DictionaryAttr>("goldengate.bridgeConstructor"), getFASEDConfiguredCapacity(c));
    return getFASEDGeometry(c); // Historical isolated AR boundary fixture.
  }
};
// Feedback observations traverse the actual sim hierarchy: multi-model stages
// interleave wrappers, so there is no fixed number of hops to one releaser.
// Check every use before any ports or instances are changed.
inline mlir::LogicalResult getFASEDResponsePath(
    circt::firrtl::CircuitOp circuit,llvm::StringRef bottom,
    llvm::StringRef observation,
    llvm::SmallVectorImpl<circt::firrtl::FModuleOp> &modules,
    llvm::SmallVectorImpl<circt::firrtl::InstanceOp> &chain,std::string &error) {
  using namespace mlir;
  using namespace circt::firrtl;
  auto reject=[&](const char *why){error=why;return failure();};
  auto find=[&](llvm::StringRef name){
    FModuleOp result;
    for(auto m:circuit.getOps<FModuleOp>())if(m.getName()==name)result=m;
    return result;
  };
  auto current=find(circuit.getName());
  std::set<Operation *> visited;
  while(current) {
    if(!visited.insert(current.getOperation()).second)
      return reject("FASED response path is recursive");
    for(auto p:current.getPorts())if(p.name==observation)
      return reject("FASED response observation already exists");
    llvm::SmallVector<InstanceOp> uses;
    circuit.walk([&](InstanceOp i){if(i.getModuleName()==current.getName())uses.push_back(i);});
    if(modules.empty()?!uses.empty():uses.size()!=1)
      return reject("FASED response path needs unique instances and an uninstantiated top");
    if(!modules.empty() && (uses[0]!=chain.back() ||
        uses[0]->getParentOfType<FModuleOp>()!=modules.back()))
      return reject("FASED response path has an unexpected instance use");
    modules.push_back(current);
    if(current.getName()==bottom)return success();
    InstanceOp sim;
    for(auto i:current.getOps<InstanceOp>())if(i.getInstanceName()=="sim") {
      if(sim)return reject("FASED response path has duplicate sim instances");
      sim=i;
    }
    if(!sim)return reject("FASED response path cannot reach the selected releaser");
    chain.push_back(sim);current=find(sim.getModuleName());
  }
  return reject("FASED response path needs concrete sim modules");
}
template<typename Build>
mlir::LogicalResult runFASEDModelStage(circt::firrtl::CircuitOp circuit,
    std::string &error,Build build,bool allowStandalone=false) {
  unsigned count=1;
  bool hasEngine=false,hasConstructor=false;
  for(auto m:circuit.getOps<circt::firrtl::FModuleOp>())
    hasEngine|=m.getName()=="GGFASEDTokenEngine" || m.getName().starts_with("GGFASEDTokenEngine_");
  if(auto raw=circuit->getAttrOfType<mlir::ArrayAttr>("rawAnnotations"))
    for(auto a:raw)if(auto d=mlir::dyn_cast<mlir::DictionaryAttr>(a))
      hasConstructor|=d.getAs<mlir::StringAttr>("class")=="firesim.lib.bridgeutils.BridgeIOAnnotation" &&
          d.getAs<mlir::StringAttr>("widgetClass")=="midas.models.FASEDMemoryTimingModel";
  if(!(allowStandalone && !hasEngine && !hasConstructor) &&
      mlir::failed(getFASEDModelCount(circuit,count,error)))return mlir::failure();
  bool selected=circuit.getName().starts_with("GGSelectedPrint");
  if(count>1)for(unsigned i=0;i<count;++i)
    if(mlir::failed(build(circuit,i,count,selected,true,error)))return mlir::failure();
  for(unsigned i=0;i<count;++i)
    if(mlir::failed(build(circuit,i,count,selected,false,error)))return mlir::failure();
  return mlir::success();
}
}
