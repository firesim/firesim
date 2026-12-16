// See LICENSE for license details.
#include "goldengate/CospikeDriverHeader.h"
#include "goldengate/CospikeHeader.h"
#include "goldengate/CospikeControl.h"
#include "goldengate/CospikeConfig.h"
#include "goldengate/CospikeValidation.h"
#include "goldengate/CPUStreamQueue.h"
#include "goldengate/FIRRTLModuleEquivalence.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/TargetUtils.h"
#include "FIRRTLDriverRoutes.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "llvm/Support/MathExtras.h"
#include "llvm/ADT/APSInt.h"
#include <map>
#include <set>
using namespace mlir;
using namespace circt::firrtl;
namespace {
using Ref=circt::FieldRef;
using Routes=goldengate::detail::DriverRoutes;
}

LogicalResult goldengate::prepareCospikeDriverHeader(CircuitOp circuit,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations");if(!raw)return reject("Cospike header needs retained annotations");
  DictionaryAttr output;unsigned outputIndex=0;
  for(auto [i,attr]:llvm::enumerate(raw)) {
    auto row=dyn_cast<DictionaryAttr>(attr);if(!row)return reject("Cospike header annotation is malformed");
    if(row.getAs<StringAttr>("class")==AnnotationClasses::OutputFile&&row.getAs<StringAttr>("fileSuffix")==".const.h") {
      if(output)return reject("Cospike driver header output is ambiguous");output=row;outputIndex=i;
    }
  }
  auto previous=output?output.getAs<StringAttr>("body"):StringAttr{};
  if(!previous||output.get("goldengate.cospikeHeader"))return reject("Cospike driver needs one unextended driver header");
  Routes routes(circuit);auto top=routes.find(circuit.getName());auto transport=routes.find("GGCPUStreamRead");
  SmallVector<InstanceOp> transportPath;
  auto clock=routes.port(top,"hostClock")?"hostClock":"clock",reset=routes.port(top,"hostReset")?"hostReset":"reset";
  if(!transport||!routes.path(transport,transportPath)||!routes.clocks(transport,clock,reset))return reject("Cospike driver needs a uniquely live clocked CPU stream transport");
  auto sources=transport->getAttrOfType<ArrayAttr>("goldengate.sourceStreams");
  auto window=transport->getAttrOfType<IntegerAttr>("goldengate.streamAddressSpaceBits");
  if(!sources||sources.empty()||!window||window.getInt()<1||window.getInt()>63)return reject("Cospike driver needs an allocated outgoing stream catalog");
  uint64_t maximumDepth=0;std::set<std::string> names,ports;
  for(auto [i,attr]:llvm::enumerate(sources)) {
    auto row=dyn_cast<DictionaryAttr>(attr);auto name=row?row.getAs<StringAttr>("name"):StringAttr{};
    auto port=row?row.getAs<StringAttr>("port"):StringAttr{};auto depth=row?row.getAs<IntegerAttr>("depth"):IntegerAttr{};
    auto index=row?row.getAs<IntegerAttr>("index"):IntegerAttr{};auto width=row?row.getAs<IntegerAttr>("widthBytes"):IntegerAttr{};
    auto base=row?row.getAs<IntegerAttr>("bufferBaseAddress"):IntegerAttr{};
    if(!name||!port||!names.insert(name.getValue().str()).second||!ports.insert(port.getValue().str()).second||
        !depth||depth.getInt()<1||uint64_t(depth.getInt())>UINT32_MAX||!index||index.getInt()!=int64_t(i)||
        !width||width.getInt()!=64||!base||base.getValue().getBitWidth()>64||
        uint64_t(i)>(UINT64_MAX>>window.getInt())||base.getValue().getZExtValue()!=(uint64_t(i)<<window.getInt()))
      return reject("Cospike shared stream allocation is inconsistent");
    maximumDepth=std::max(maximumDepth,uint64_t(depth.getInt()));
  }
  if(window.getInt()!=int64_t(llvm::Log2_64_Ceil(maximumDepth*64)))return reject("Cospike stream window differs from allocated source depths");
  if(failed(validateCospikeCPUControls(circuit,error)))return failure();
  std::string snippet;unsigned count=0;std::set<unsigned> allocated;
  for(auto attr:raw) {
    auto bridge=cast<DictionaryAttr>(attr);
    if(bridge.getAs<StringAttr>("class")!=AnnotationClasses::BridgeIO||
        bridge.getAs<StringAttr>("widgetClass")!="firechip.goldengateimplementations.CospikeBridgeModule")continue;
    std::string suffix=count?"_"+std::to_string(count):"";
    FModuleOp engine;
    if(failed(validateCospikeBridge(circuit,bridge,count,engine,error)))return failure();
    auto queue=routes.find("GGCospikeStreamQueue6144"+suffix);
    SmallVector<InstanceOp> queuePath;
    auto key=bridge.getAs<DictionaryAttr>("widgetConstructorKey");
    if(!queue||!routes.path(queue,queuePath)||!routes.clocks(queue,clock,reset))
      return reject("Cospike constructors need a uniquely live clocked stream queue");
    auto *ctx=circuit.getContext();OpBuilder b(ctx);OwningOpRef<ModuleOp> seed=ModuleOp::create(circuit.getLoc());
    b.setInsertionPointToStart(seed->getBody());auto scope=b.create<CircuitOp>(circuit.getLoc(),b.getStringAttr("CospikeQueueValidation"));
    auto expectedQueue=createCPUStreamQueue6144(scope,queue.getName());
    auto parameters=b.getDictionaryAttr({b.getNamedAttr("name",b.getStringAttr("COSPIKEBRIDGEMODULE_"+std::to_string(count)+"_to_cpu_stream")),
        b.getNamedAttr("index",b.getI64IntegerAttr(count)),b.getNamedAttr("depth",b.getI64IntegerAttr(6144)),b.getNamedAttr("widthBytes",b.getI64IntegerAttr(64))});
    expectedQueue->setAttr("goldengate.streamParameters",parameters);
    if(!haveEquivalentFIRRTLModuleDefinitions(queue,expectedQueue))return reject("Cospike stream queue differs from its complete source definition");
    bool connected=true;
    routes.flatten(engine.getPortType(3),getFieldRefFromValue(queue.getArgument(2)),getFieldRefFromValue(engine.getArgument(3)),false,
        [&](Ref dest,Ref src){connected &= routes.trace(dest,src);});
    if(!connected)return reject("Cospike engine is disconnected from its allocated queue");
    unsigned streamIndex=0,matches=0;
    for(auto [i,a]:llvm::enumerate(sources)) {
      auto row=cast<DictionaryAttr>(a);auto name=row.getAs<StringAttr>("name"),port=row.getAs<StringAttr>("port");
      if(name==parameters.getAs<StringAttr>("name")||port=="cospike_stream"+suffix) {
        if(name!=parameters.getAs<StringAttr>("name")||port!="cospike_stream"+suffix||row.getAs<IntegerAttr>("depth").getInt()!=6144)
          return reject("Cospike queue identity differs from its shared stream allocation");
        streamIndex=i;++matches;
      }
    }
    if(matches!=1||!allocated.insert(streamIndex).second||transport.getNumPorts()<=2+streamIndex||
        transport.getPortDirection(2+streamIndex)!=Direction::In||transport.getPortType(2+streamIndex)!=queue.getPortType(3))
      return reject("Cospike driver has a missing, aliased or mistyped stream slot");
    connected=true;
    routes.flatten(queue.getPortType(3),getFieldRefFromValue(transport.getArgument(2+streamIndex)),getFieldRefFromValue(queue.getArgument(3)),false,
        [&](Ref dest,Ref src){connected &= routes.trace(dest,src);});
    if(!connected)return reject("Cospike driver transport is disconnected from its original queue");
    std::string constructor;
    if(failed(renderCospikeConstructor(key,count,streamIndex,constructor,error)))return failure();
    snippet+=constructor;++count;
  }
  if(!count)return reject("Cospike header has no native bridge constructor");
  OpBuilder b(circuit.getContext());NamedAttrList updated(output);updated.set("body",b.getStringAttr(previous.getValue().str()+snippet));
  updated.set("goldengate.cospikeHeader",b.getBoolAttr(true));SmallVector<Attribute> annotations(raw.begin(),raw.end());
  annotations[outputIndex]=updated.getDictionary(circuit.getContext());circuit->setAttr("rawAnnotations",b.getArrayAttr(annotations));return success();
}
