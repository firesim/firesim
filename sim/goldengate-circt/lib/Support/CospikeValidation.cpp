// See LICENSE for license details.
#include "goldengate/CospikeValidation.h"
#include "goldengate/CospikeConfig.h"
#include "goldengate/CospikeTokenEngine.h"
#include "goldengate/FIRRTLModuleEquivalence.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/TargetUtils.h"
#include "FIRRTLDriverRoutes.h"
#include "llvm/ADT/APSInt.h"
#include <map>
#include <set>
using namespace mlir;
using namespace circt::firrtl;
namespace {
using Ref=circt::FieldRef;
using Routes=goldengate::detail::DriverRoutes;
Ref member(Ref value,Type type,StringRef name) {
  auto bundle=dyn_cast<BundleType>(type);auto index=bundle?bundle.getElementIndex(name):std::nullopt;
  return index?value.getSubField(bundle.getFieldID(*index)):Ref{};
}
Type memberType(Type type,StringRef name) {
  auto bundle=dyn_cast<BundleType>(type);auto field=bundle?bundle.getElement(name):std::nullopt;
  return field?field->type:Type{};
}
// Stop at the exact original channel-valid and engine-ready identities. Only
// transparent unique forwarding, source constants and native ANDs are allowed.
std::string predicate(Routes &routes,Ref value,const std::map<Ref,std::string> &leaves,
    std::set<Ref> &active) {
  if(!value)return "invalid";
  auto leaf=leaves.find(value);if(leaf!=leaves.end())return leaf->second;
  if(!active.insert(value).second)return "invalid";
  auto finish=[&](std::string result){active.erase(value);return result;};
  auto owner=dyn_cast<FModuleOp>(value.getValue().getParentBlock()->getParentOp());
  if(!owner)return finish("invalid");
  routes.collect(owner);auto found=routes.drivers[owner].find(value);
  if(found!=routes.drivers[owner].end()) {
    if(found->second.size()!=1)return finish("invalid");
    return finish(predicate(routes,found->second.front(),leaves,active));
  }
  if(auto argument=dyn_cast<BlockArgument>(value.getValue())) {
    SmallVector<InstanceOp> path;if(!routes.path(owner,path)||path.empty())return finish("invalid");
    return finish(predicate(routes,Ref(path.back().getResult(argument.getArgNumber()),value.getFieldID()),leaves,active));
  }
  auto result=dyn_cast<OpResult>(value.getValue());auto *op=result?result.getOwner():nullptr;
  if(auto instance=dyn_cast_or_null<InstanceOp>(op)) {
    auto child=routes.find(instance.getModuleName());if(!child)return finish("invalid");
    return finish(predicate(routes,Ref(child.getArgument(result.getResultNumber()),value.getFieldID()),leaves,active));
  }
  if(value.getFieldID())return finish("invalid");
  if(auto constant=dyn_cast_or_null<ConstantOp>(op)) {
    if(constant.getValue().getBitWidth()!=1)return finish("invalid");
    return finish(constant.getValue().isOne()?"1":"0");
  }
  if(auto node=dyn_cast_or_null<NodeOp>(op))return finish(predicate(routes,getFieldRefFromValue(node.getInput()),leaves,active));
  if(isa_and_nonnull<AndPrimOp>(op)) {
    auto a=predicate(routes,getFieldRefFromValue(op->getOperand(0)),leaves,active);
    auto b=predicate(routes,getFieldRefFromValue(op->getOperand(1)),leaves,active);
    if(a=="invalid"||b=="invalid")return finish("invalid");
    return finish("and("+a+","+b+")");
  }
  return finish("invalid");
}
bool channels(CircuitOp circuit,Routes &routes,FModuleOp engine,DictionaryAttr bridge,
    const goldengate::CospikeConfig &config,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return false;};
  auto mapping=bridge.getAs<DictionaryAttr>("channelMapping");
  if(!mapping||mapping.size()!=config.names.size())return reject("Cospike driver needs its complete original channel mapping");
  auto hport=engine.getArgument(2);auto htype=hport.getType();
  auto payload=member(getFieldRefFromValue(hport),htype,"hBits");auto ptype=memberType(htype,"hBits");
  auto toHost=member(getFieldRefFromValue(hport),htype,"toHost");auto thtype=memberType(htype,"toHost");
  Ref ready=member(toHost,thtype,"hReady");std::map<Ref,std::string> leaves{{ready,"R"}};
  SmallVector<Ref> tokens;SmallVector<Type> types;StringAttr clock;
  auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  for(auto [i,name]:llvm::enumerate(config.names)) {
    auto global=mapping.getAs<StringAttr>(name);DictionaryAttr channel;
    if(!global)return reject("Cospike driver channel mapping has a missing identity");
    for(auto attr:raw)if(auto row=dyn_cast<DictionaryAttr>(attr))
      if(row.getAs<StringAttr>("class")==goldengate::AnnotationClasses::ChannelConnection&&row.getAs<StringAttr>("globalName")==global) {
        if(channel)return reject("Cospike driver channel identity is ambiguous");channel=row;
      }
    auto info=channel?channel.getAs<DictionaryAttr>("channelInfo"):DictionaryAttr{};
    auto latency=info?info.getAs<IntegerAttr>("latency"):IntegerAttr{};
    auto currentClock=channel?channel.getAs<StringAttr>("clock"):StringAttr{};
    auto sources=channel?channel.getAs<ArrayAttr>("sources"):ArrayAttr{};
    auto sinks=channel?channel.getAs<ArrayAttr>("sinks"):ArrayAttr{};
    if(!info||info.getAs<StringAttr>("class")!=goldengate::AnnotationClasses::PipeChannel||!latency||latency.getInt()!=1||
        !sources||sources.size()!=1||!sinks||sinks.size()!=1||!currentClock||
        !goldengate::isScalarClockAnnotationTarget(circuit,currentClock.getValue())||(clock&&clock!=currentClock))
      return reject("Cospike driver needs uniquely bound latency-one channels on one target clock");
    clock=currentClock;
    auto from=dyn_cast<StringAttr>(sources[0]),to=dyn_cast<StringAttr>(sinks[0]);
    auto source=from?goldengate::resolveAnnotationTarget(circuit,from.getValue(),error):std::nullopt;
    auto sink=to?goldengate::resolveAnnotationTarget(circuit,to.getValue(),error):std::nullopt;
    auto owner=source?dyn_cast<FModuleOp>(source->module.getOperation()):FModuleOp{};
    auto token=owner&&source->port?dyn_cast<BundleType>(owner.getPortType(*source->port)):BundleType{};
    auto bits=token?token.getElementIndex("bits"):std::nullopt;
    auto field=member(payload,ptype,name);
    if(!owner||!source->port||!token||token.getNumElements()!=3||!bits||source->fieldID!=token.getFieldID(*bits)||
        owner.getPortDirection(*source->port)!=Direction::Out||
        token.getElement("bits")->isFlip||
        memberType(token,"bits")!=UIntType::get(circuit.getContext(),config.widths[i])||
        !token.getElement("valid")||token.getElement("valid")->isFlip||
        token.getElement("valid")->type!=UIntType::get(circuit.getContext(),1)||
        !token.getElement("ready")||!token.getElement("ready")->isFlip||
        token.getElement("ready")->type!=UIntType::get(circuit.getContext(),1)||
        !sink||sink->module.getOperation()!=engine.getOperation()||sink->port!=2||sink->fieldID!=field.getFieldID())
      return reject("Cospike driver channel source/sink identity or width differs");
    auto ref=getFieldRefFromValue(owner.getArgument(*source->port));
    if(!routes.trace(field,member(ref,token,"bits")))return reject("Cospike payload is disconnected from its original channel");
    if(!leaves.emplace(member(ref,token,"valid"),"V"+std::to_string(i)).second)
      return reject("Cospike driver channels alias original token identities");
    tokens.push_back(ref);types.push_back(token);
  }
  auto evaluate=[&](Ref value){std::set<Ref> active;return predicate(routes,value,leaves,active);};
  std::string all="1";
  for(unsigned i=0;i<tokens.size();++i)all="and("+all+",V"+std::to_string(i)+")";
  if(evaluate(member(toHost,thtype,"hValid"))!=all)return reject("Cospike HostPort valid differs from its original channels");
  for(unsigned i=0;i<tokens.size();++i) {
    std::string expected="R";
    for(unsigned j=0;j<tokens.size();++j)if(i!=j)expected="and("+expected+",V"+std::to_string(j)+")";
    if(evaluate(member(tokens[i],types[i],"ready"))!=expected)
      return reject("Cospike channel readiness differs from source self-excluded predicates");
  }
  auto fromHost=member(getFieldRefFromValue(hport),htype,"fromHost");
  if(evaluate(member(fromHost,memberType(htype,"fromHost"),"hReady"))!="1")
    return reject("Cospike unidirectional HostPort ready differs");
  return true;
}
}
LogicalResult goldengate::validateCospikeBridge(CircuitOp circuit,
    DictionaryAttr bridge,unsigned index,FModuleOp &result,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(!circuit||!bridge||bridge.getAs<StringAttr>("class")!=AnnotationClasses::BridgeIO||
      bridge.getAs<StringAttr>("widgetClass")!="firechip.goldengateimplementations.CospikeBridgeModule")
    return reject("Cospike validation needs an original retained bridge constructor");
  auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if(!raw)return reject("Cospike validation needs retained original channel annotations");
  Routes routes(circuit);auto top=routes.find(circuit.getName());
  auto clock=routes.port(top,"hostClock")?"hostClock":"clock";
  auto reset=routes.port(top,"hostReset")?"hostReset":"reset";
  std::string name="GGCospikeTokenEngine"+(index?"_"+std::to_string(index):"");
  auto engine=routes.find(name);SmallVector<InstanceOp> path;
  auto key=bridge.getAs<DictionaryAttr>("widgetConstructorKey");CospikeConfig config;
  auto target=bridge.getAs<StringAttr>("target");
  auto resolved=target?resolveAnnotationTarget(circuit,target.getValue(),error):std::nullopt;
  if(!config.parse(key)||!engine||!resolved||resolved->module.getOperation()!=engine.getOperation()||
      resolved->port!=2||resolved->fieldID!=0||!routes.path(engine,path)||
      !routes.clocks(engine,clock,reset))
    return reject("Cospike constructors need distinct uniquely live clocked original engine HostPorts");
  OwningOpRef<FModuleOp> expected;
  if(failed(buildCospikeTokenEngine(*circuit.getContext(),circuit.getLoc(),key,engine.getName(),expected,error)))return failure();
  if(!haveEquivalentFIRRTLModuleDefinitions(engine,*expected))
    return reject("Cospike token engine differs from the complete source definition");
  if(!channels(circuit,routes,engine,bridge,config,error))return failure();
  result=engine;return success();
}
