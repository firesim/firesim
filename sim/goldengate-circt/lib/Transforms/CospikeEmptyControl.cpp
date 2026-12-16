// See LICENSE for license details.
#include "goldengate/CospikeControl.h"
#include "goldengate/RegisterBankAXIAdapter.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Verifier.h"
#include <limits>
using namespace mlir;
using namespace circt::firrtl;
LogicalResult goldengate::buildCospikeEmptyControl(MLIRContext &context,
    Location location,unsigned addressBits,unsigned idBits,StringRef name,
    unsigned widgetIndex,OwningOpRef<FModuleOp> &result,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(addressBits<3||addressBits>63||!idBits||idBits>unsigned(std::numeric_limits<int>::max())||name.empty()||name.contains('\0'))
    return reject("empty Cospike control needs valid source address/ID geometry and module identity");
  OpBuilder b(&context);OwningOpRef<ModuleOp> root=ModuleOp::create(location);
  b.setInsertionPointToStart(root->getBody());auto circuit=b.create<CircuitOp>(location,b.getStringAttr(name));
  auto adapter=detail::buildRegisterBankAXIAdapter(circuit,0,addressBits,idBits,name);
  adapter->setAttr("goldengate.mmioRegisters",b.getArrayAttr({}));
  adapter->setAttr("goldengate.cospikeEmptyControl",b.getDictionaryAttr({
      b.getNamedAttr("addressBits",b.getI32IntegerAttr(addressBits)),
      b.getNamedAttr("idBits",b.getI32IntegerAttr(idBits)),
      b.getNamedAttr("widgetIndex",b.getI64IntegerAttr(widgetIndex)),
      b.getNamedAttr("registerCount",b.getI64IntegerAttr(0)),
      b.getNamedAttr("regionBytes",b.getI64IntegerAttr(2))}));
  if(failed(verify(*root)))return reject("original empty Cospike control produced invalid FIRRTL");
  adapter->remove();result=OwningOpRef<FModuleOp>(adapter);return success();
}
