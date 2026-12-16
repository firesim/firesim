// See LICENSE for license details.
#include "goldengate/CospikeControl.h"
#include "goldengate/CospikeValidation.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/FIRRTLModuleEquivalence.h"
#include "goldengate/RetainedAnnotationLiterals.h"
#include "../Support/FIRRTLDriverRoutes.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Verifier.h"
#include <functional>
#include <set>
using namespace mlir;using namespace circt::firrtl;
namespace {
std::string suffix(unsigned i){return i?"_"+std::to_string(i):"";}
bool isCospike(DictionaryAttr row){auto cls=row?row.getAs<StringAttr>("class"):StringAttr{};auto widget=row?row.getAs<StringAttr>("widgetClass"):StringAttr{};return cls&&widget&&cls==goldengate::AnnotationClasses::BridgeIO&&widget=="firechip.goldengateimplementations.CospikeBridgeModule";}
}
LogicalResult goldengate::attachCospikeControls(CircuitOp c,unsigned addressBits,
    unsigned idBits,std::string &error){
 auto reject=[&](StringRef why){error=why.str();return failure();};
 auto raw=c->getAttrOfType<ArrayAttr>("rawAnnotations");detail::DriverRoutes routes(c);auto inner=routes.find(c.getName());
 if(!raw||!inner)return reject("Cospike control attachment needs an active retained boundary");
 SmallVector<DictionaryAttr> bridges;for(auto attr:raw)if(auto row=dyn_cast<DictionaryAttr>(attr);isCospike(row))bridges.push_back(row);
 if(bridges.empty())return reject("Cospike control attachment has no retained constructor");
 constexpr StringLiteral wrapperName="GGCospikeControlWrapper";
 for(auto m:c.getOps<FModuleLike>())if(m.getModuleName()==wrapperName||m.getModuleName().starts_with("GGCospikeMCRFile")||m->hasAttr("goldengate.cospikeEmptyControl"))return reject("Cospike empty control names already exist");
 bool used=false;c.walk([&](InstanceOp i){used|=i.getModuleName()==inner.getName();});
 auto clk=routes.port(inner,"hostClock"),rst=routes.port(inner,"hostReset");
 if(used||!clk||!rst||inner.getPortDirection(*clk)!=Direction::In||inner.getPortDirection(*rst)!=Direction::In||inner.getPortType(*clk)!=ClockType::get(c.getContext())||inner.getPortType(*rst)!=UIntType::get(c.getContext(),1))return reject("Cospike empty control needs uninstantiated host-clock/reset boundary");
 SmallVector<OwningOpRef<FModuleOp>, 0> staged;
 for(auto [i,bridge]:llvm::enumerate(bridges)){
  FModuleOp producer;if(failed(validateCospikeBridge(c,bridge,i,producer,error)))return failure();
  if(routes.port(inner,"cospike_ctrl"+suffix(i)))return reject("Cospike control input already exists");
  OwningOpRef<FModuleOp> control;if(failed(buildCospikeEmptyControl(*c.getContext(),c.getLoc(),addressBits,idBits,"GGCospikeMCRFile"+suffix(i),i,control,error)))return failure();staged.push_back(std::move(control));
 }
 auto *ctx=c.getContext();OpBuilder b(ctx);auto loc=c.getLoc();SmallVector<PortInfo> ports(inner.getPorts());SmallVector<FModuleOp> controls;
 for(auto [i,owned]:llvm::enumerate(staged)){auto control=owned.release();c.getBodyBlock()->getOperations().push_back(control.getOperation());controls.push_back(control);ports.push_back({b.getStringAttr("cospike_ctrl"+suffix(i)),control.getPortType(2),Direction::In});}
 b.setInsertionPointToEnd(c.getBodyBlock());auto wrapper=b.create<FModuleOp>(loc,b.getStringAttr(wrapperName),inner.getConventionAttr(),ports);b.setInsertionPointToStart(wrapper.getBodyBlock());auto sim=b.create<InstanceOp>(loc,inner,"sim");
 for(auto [i,p]:llvm::enumerate(inner.getPorts()))b.create<ConnectOp>(loc,p.direction==Direction::In?sim.getResult(i):wrapper.getArgument(i),p.direction==Direction::In?wrapper.getArgument(i):sim.getResult(i));
 for(auto [i,control]:llvm::enumerate(controls)){auto instance=b.create<InstanceOp>(loc,control,"CospikeBridgeModule_"+std::to_string(i)+"_crFile");b.create<StrictConnectOp>(loc,instance.getResult(0),wrapper.getArgument(*clk));b.create<StrictConnectOp>(loc,instance.getResult(1),wrapper.getArgument(*rst));b.create<ConnectOp>(loc,instance.getResult(2),wrapper.getArgument(inner.getNumPorts()+i));}
 std::string old="~"+c.getName().str(),next="~"+wrapperName.str(),prefix="|"+inner.getName().str()+">";
 std::function<Attribute(Attribute)> retarget=[&](Attribute a)->Attribute{
  if(auto s=dyn_cast<StringAttr>(a)){auto value=s.getValue();if(value==old)return b.getStringAttr(next);if(!value.consume_front(old+"|"))return a;std::string tail="|"+value.str();StringRef local(tail);if(local.consume_front(prefix)){auto name=local.take_front(local.find_first_of(".["));if(routes.port(inner,name))tail.replace(0,prefix.size(),"|"+wrapperName.str()+">");}return b.getStringAttr(next+tail);}
  if(auto arr=dyn_cast<ArrayAttr>(a)){SmallVector<Attribute> out;for(auto v:arr)out.push_back(retarget(v));return b.getArrayAttr(out);}
  if(auto d=dyn_cast<DictionaryAttr>(a)){NamedAttrList out;for(auto item:d)out.set(item.getName(),isRetainedAnnotationLiteral(item.getName().getValue())?item.getValue():retarget(item.getValue()));return out.getDictionary(ctx);}return a;
 };
 c->setAttr("rawAnnotations",retarget(raw));c.setName(wrapperName);return success();
}
