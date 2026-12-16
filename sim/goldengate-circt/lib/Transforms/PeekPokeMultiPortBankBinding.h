// See LICENSE for license details.
#pragma once
#include "goldengate/PeekPokeMultiPortBank.h"
#include "goldengate/RetainedAnnotationLiterals.h"
#include <functional>
namespace {
mlir::LogicalResult attachMultiPortPeekPokeBank(circt::firrtl::CircuitOp circuit,
    circt::firrtl::FModuleOp inner,circt::firrtl::FModuleOp engine,mlir::ArrayAttr raw,
    std::string &error) {
  using namespace mlir;using namespace circt::firrtl;using namespace goldengate::detail;
  auto reject=[&](StringRef text){error=text.str();return failure();};
  PeekPokeLayout layout;
  if(failed(validateMultiPortPeekPoke(circuit,engine,{},{},layout,error)))return failure();
  auto *ctx=circuit.getContext();OpBuilder b(ctx);auto loc=circuit.getLoc();
  auto bit=UIntType::get(ctx,1);auto control=peekPokeControl(ctx,layout);
  std::optional<unsigned> clock,reset,cycle;
  for(auto [i,p]:llvm::enumerate(inner.getPorts())) {
    if(p.name=="peekPokeBridge_mcr")return reject("PeekPoke MCR port already exists");
    if(p.name=="hostClock"&&p.type==ClockType::get(ctx)&&p.direction==Direction::In)clock=i;
    if(p.name=="hostReset"&&p.type==bit&&p.direction==Direction::In)reset=i;
    if(p.name=="peekPokeBridge_cycle"&&p.type==control&&p.direction==Direction::Out)cycle=i;
  }
  bool used=false;circuit.walk([&](InstanceOp instance){used|=instance.getModuleName()==inner.getName();});
  if(!clock||!reset||!cycle||used)return reject("PeekPoke variable MMIO requires an uninstantiated exact cycle boundary and host controls");
  auto queue=buildPeekPokeStepQueue(circuit),bank=buildMultiPortPeekPokeBank(circuit,layout,queue);
  SmallVector<unsigned> copied;SmallVector<PortInfo> ports;
  for(auto [i,p]:llvm::enumerate(inner.getPorts()))if(i!=*cycle){copied.push_back(i);ports.push_back(p);}
  ports.push_back({b.getStringAttr("peekPokeBridge_mcr"),peekPokeMCR(ctx,layout.words),Direction::Out});
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper=b.create<FModuleOp>(loc,b.getStringAttr("GGPeekPokeMMIOWrapper"),inner.getConventionAttr(),ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim=b.create<InstanceOp>(loc,inner,"sim"),registers=b.create<InstanceOp>(loc,bank,"peekPokeRegisters");
  for(auto [j,i]:llvm::enumerate(copied)) {
    auto direction=inner.getPortDirection(i);Value out=wrapper.getArgument(j);
    b.create<ConnectOp>(loc,direction==Direction::In?sim.getResult(i):out,direction==Direction::In?out:sim.getResult(i));
  }
  auto outer=[&](unsigned index){return wrapper.getArgument(llvm::find(copied,index)-copied.begin());};
  b.create<StrictConnectOp>(loc,registers.getResult(0),outer(*clock));b.create<StrictConnectOp>(loc,registers.getResult(1),outer(*reset));
  b.create<ConnectOp>(loc,registers.getResult(2),sim.getResult(*cycle));
  b.create<ConnectOp>(loc,wrapper.getArgument(wrapper.getNumPorts()-1),registers.getResult(3));
  std::string before="~"+circuit.getName().str(),after="~GGPeekPokeMMIOWrapper",prefix="|"+inner.getName().str()+">";
  std::function<Attribute(Attribute)> retarget=[&](Attribute attr)->Attribute {
    if(auto text=dyn_cast<StringAttr>(attr)) {
      auto value=text.getValue();if(value==before)return b.getStringAttr(after);
      if(!value.consume_front(before+"|"))return attr;
      std::string suffix="|"+value.str();StringRef local(suffix);
      if(local.consume_front(prefix)) {
        auto name=local.take_front(local.find_first_of(".["));
        for(auto i:copied)if(name==inner.getPortName(i)){suffix.replace(0,prefix.size(),"|GGPeekPokeMMIOWrapper>");break;}
      }
      return b.getStringAttr(after+suffix);
    }
    if(auto array=dyn_cast<ArrayAttr>(attr)) {
      SmallVector<Attribute> values;for(auto value:array)values.push_back(retarget(value));return b.getArrayAttr(values);
    }
    if(auto dictionary=dyn_cast<DictionaryAttr>(attr)) {
      NamedAttrList values;
      for(auto value:dictionary)values.set(value.getName(),goldengate::isRetainedAnnotationLiteral(value.getName().getValue())?
          value.getValue():retarget(value.getValue()));
      return values.getDictionary(ctx);
    }
    return attr;
  };
  circuit->setAttr("rawAnnotations",retarget(raw));circuit.setName(wrapper.getName());return success();
}
} // namespace
