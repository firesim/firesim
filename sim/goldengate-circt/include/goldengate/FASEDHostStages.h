// See LICENSE for license details.
#pragma once
#include "goldengate/FASEDModelStage.h"
#include <set>

namespace goldengate {
// Host transport keeps the constructor's complete ID space. Data alone is
// normalized to the host beat width before translation and source arbitration.
inline circt::firrtl::BundleType getFASEDHostMasterType(
    mlir::MLIRContext *ctx, unsigned addrBits, unsigned idBits,
    unsigned dataBits = 64) {
  using namespace mlir; using namespace circt::firrtl;
  auto u = [&](unsigned w) { return UIntType::get(ctx,w,false); };
  auto token = [&](llvm::ArrayRef<std::pair<llvm::StringRef,unsigned>> fields) {
    llvm::SmallVector<BundleType::BundleElement> payload;
    for (auto [name,width] : fields)
      payload.push_back({StringAttr::get(ctx,name),false,u(width)});
    return BundleType::get(ctx,{{StringAttr::get(ctx,"ready"),true,u(1)},
      {StringAttr::get(ctx,"valid"),false,u(1)},
      {StringAttr::get(ctx,"bits"),false,BundleType::get(ctx,payload)}});
  };
  auto address=token({{"id",idBits},{"qos",4},{"prot",3},{"cache",4},
    {"lock",1},{"burst",2},{"size",3},{"len",8},{"addr",addrBits}});
  return BundleType::get(ctx,{{StringAttr::get(ctx,"aw"),false,address},
    {StringAttr::get(ctx,"w"),false,token({{"strb",dataBits/8},{"last",1},{"data",dataBits}})},
    {StringAttr::get(ctx,"b"),true,token({{"id",idBits},{"resp",2}})},
    {StringAttr::get(ctx,"ar"),false,address},
    {StringAttr::get(ctx,"r"),true,token({{"id",idBits},{"last",1},{"data",dataBits},{"resp",2}})}});
}

template<typename Build>
mlir::LogicalResult runFASEDHostStage(circt::firrtl::CircuitOp circuit,
    std::string &error,Build build) {
  using namespace mlir; using namespace circt::firrtl;
  unsigned count;
  if(failed(getFASEDModelCount(circuit,count,error)))return failure();
  // Historical standalone host fixtures prohibit an unrecognized memory engine.
  if(count==1)for(auto m:circuit.getOps<FModuleOp>())
    if(m.getName()!="GGFASEDTokenEngine")
      if(auto key=m->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor"))
        if(getFASEDEffectiveEdge(circuit, key)) {
          error="FASED host transport has an unrecognized memory constructor";
          return failure();
        }
  for(unsigned i=0;i<count;++i)
    if(failed(build(i,count,true)))return failure();
  for(unsigned i=0;i<count;++i)
    if(failed(build(i,count,false)))return failure();
  return success();
}

// Each model's translation owns its own deinterleaver and host queues. Check
// the real instance path because other models' wrappers intervene between it
// and the global top. Every path module must have a unique live sim instance.
inline mlir::LogicalResult checkFASEDHostOwner(
    circt::firrtl::CircuitOp circuit,llvm::StringRef owner,std::string &error) {
  using namespace mlir; using namespace circt::firrtl;
  auto reject=[&](){error="FASED host transport requires unique sim paths and an uninstantiated top";return failure();};
  auto find=[&](llvm::StringRef name){FModuleOp result;for(auto m:circuit.getOps<FModuleOp>())if(m.getName()==name)result=m;return result;};
  auto current=find(circuit.getName());InstanceOp previous;
  std::set<Operation *> seen;
  while(current) {
    if(!seen.insert(current.getOperation()).second)return reject();
    llvm::SmallVector<InstanceOp> uses;
    circuit.walk([&](InstanceOp i){if(i.getModuleName()==current.getName())uses.push_back(i);});
    if(previous?(uses.size()!=1||uses[0]!=previous):!uses.empty())return reject();
    if(current.getName()==owner)return success();
    InstanceOp sim;
    for(auto i:current.getOps<InstanceOp>())if(i.getName()=="sim") {
      if(sim)return reject();sim=i;
    }
    if(!sim)return reject();
    previous=sim;current=find(sim.getModuleName());
  }
  return reject();
}
} // namespace goldengate
