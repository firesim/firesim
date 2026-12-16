// See LICENSE for license details.
#pragma once
#include "goldengate/FASEDModelStage.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/SymbolTable.h"
#include "mlir/IR/Verifier.h"
namespace goldengate {
using FASEDBankMaterializer=mlir::LogicalResult(*)(circt::firrtl::CircuitOp,
    circt::firrtl::FModuleOp &,std::string &);
inline mlir::DictionaryAttr getFASEDStageConstructor(
    circt::firrtl::CircuitOp circuit,const FASEDModelStage &stage) {
  using namespace mlir;using namespace circt::firrtl;
  for(auto m:circuit.getOps<FModuleOp>())if(m.getName()==stage.name("GGFASEDTokenEngine"))
    return m->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor");
  unsigned ordinal=0;
  if(auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations"))
    for(auto a:raw)if(auto row=dyn_cast<DictionaryAttr>(a))
      if(auto cls=row.getAs<StringAttr>("class"),widget=row.getAs<StringAttr>("widgetClass");cls&&widget&&cls=="firesim.lib.bridgeutils.BridgeIOAnnotation" &&
          widget=="midas.models.FASEDMemoryTimingModel" && ordinal++==stage.index)
        return row.getAs<DictionaryAttr>("widgetConstructorKey");
  return {};
}
// The split attach API accepts model zero's bank, then selects every later bank
// by its retained model/constructor identity. The combined add API builds banks
// in isolated circuits. All boundaries/banks are checked before publication;
// existing operations and all externally held module handles remain intact.
template<typename Build>
mlir::LogicalResult runFASEDBankStage(circt::firrtl::CircuitOp circuit,
    circt::firrtl::FModuleOp firstBank,llvm::StringRef bankBase,
    llvm::StringRef before,llvm::StringRef after,Build build,std::string &error,
    FASEDBankMaterializer materialize=nullptr) {
  using namespace mlir;using namespace circt::firrtl;
  auto reject=[&](const char *why){error=why;return failure();};
  unsigned count=1;bool engines=false;
  for(auto m:circuit.getOps<FModuleOp>())engines|=m.getName()=="GGFASEDTokenEngine"||m.getName().starts_with("GGFASEDTokenEngine_");
  if(engines && failed(getFASEDModelCount(circuit,count,error)))return failure();
  if(!engines)if(auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations")){
    unsigned constructors=0;for(auto a:raw)if(auto d=dyn_cast<DictionaryAttr>(a)){auto cls=d.getAs<StringAttr>("class"),widget=d.getAs<StringAttr>("widgetClass");constructors+=cls&&widget&&cls=="firesim.lib.bridgeutils.BridgeIOAnnotation"&&widget=="midas.models.FASEDMemoryTimingModel";}
    if(constructors>1)return reject("FASED bank attachment requires the complete mapped engine set");
  }
  if(!materialize && (!firstBank || firstBank->getParentOp()!=circuit || firstBank.getName()!=bankBase))
    return reject("FASED attachment requires model zero's materialized bank in this circuit");
  bool selected=circuit.getName().starts_with("GGSelectedPrint");
  SmallVector<FModuleOp> banks;SmallVector<OwningOpRef<ModuleOp>> staged;
  auto *ctx=circuit.getContext();OpBuilder b(ctx);
  for(unsigned i=0;i<count;++i){
    FASEDModelStage stage(i,count,selected,true,before,after);auto name=stage.name(bankBase);FModuleOp bank;
    for(auto m:circuit.getOps<FModuleLike>())if(m.getModuleName()==name)bank=dyn_cast<FModuleOp>(m.getOperation());
    if(materialize){
      for(auto m:circuit.getOps<FModuleLike>())if(m.getModuleName()==name)return reject("FASED bank symbol already exists");
      OwningOpRef<ModuleOp> root=ModuleOp::create(circuit.getLoc());b.setInsertionPointToStart(root->getBody());auto scope=b.create<CircuitOp>(circuit.getLoc(),b.getStringAttr("FASEDBankStaging"));scope->setAttrs(circuit->getAttrDictionary());scope.setName("FASEDBankStaging");
      b.setInsertionPointToStart(scope.getBodyBlock());b.create<FModuleOp>(circuit.getLoc(),b.getStringAttr("FASEDBankStaging"),ConventionAttr::get(ctx,Convention::Internal),ArrayRef<PortInfo>{});
      auto key=getFASEDStageConstructor(circuit,stage);auto engine=b.create<FModuleOp>(circuit.getLoc(),b.getStringAttr("GGFASEDTokenEngine"),ConventionAttr::get(ctx,Convention::Internal),ArrayRef<PortInfo>{});if(key)engine->setAttr("goldengate.bridgeConstructor",key);
      if(failed(materialize(scope,bank,error)))return failure();
      SymbolTable::setSymbolName(bank,name);
      if(count>1){bank->setAttr("goldengate.fasedModelIndex",b.getI32IntegerAttr(i));bank->setAttr("goldengate.bridgeConstructor",key);}
      if(failed(verify(*root)))return reject("FASED staged bank produced invalid FIRRTL");
      staged.push_back(std::move(root));
    }else if(i==0 && bank!=firstBank)return reject("FASED model zero bank identity differs");
    if(!bank)return reject("FASED attachment requires every model bank");
    if(count>1){auto ordinal=bank->getAttrOfType<IntegerAttr>("goldengate.fasedModelIndex");if(!ordinal||isa<BoolAttr>(ordinal)||ordinal.getValue().getBitWidth()>64||ordinal.getInt()!=i||bank->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor")!=getFASEDStageConstructor(circuit,stage))return reject("FASED bank identity differs from retained constructor order");}
    if(failed(build(circuit,bank,stage,error)))return failure();banks.push_back(bank);
  }
  if(materialize)for(auto bank:banks)bank->moveBefore(circuit.getBodyBlock(),circuit.getBodyBlock()->end());
  for(unsigned i=0;i<count;++i){FASEDModelStage stage(i,count,selected,false,before,after);if(failed(build(circuit,banks[i],stage,error)))return failure();}
  return success();
}
}
