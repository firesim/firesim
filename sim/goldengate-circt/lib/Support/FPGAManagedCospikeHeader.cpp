// See LICENSE for license details.
#include "goldengate/FPGAManagedCospikeHeader.h"
#include "goldengate/CospikeHeader.h"
#include "goldengate/CospikeControl.h"
#include "goldengate/CospikeValidation.h"
#include "goldengate/FPGAManagedControl.h"
#include "goldengate/FPGAManagedControlRouter.h"
#include "goldengate/FPGAManagedStreamEngine.h"
#include "goldengate/AnnotationClasses.h"
#include "FIRRTLDriverRoutes.h"
#include <set>
using namespace mlir;
using namespace circt::firrtl;
LogicalResult goldengate::prepareFPGAManagedCospikeHeader(CircuitOp circuit,
    FModuleOp control,FModuleOp transport,std::string &header,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  FPGAManagedControlRouterOptions geometry;
  SmallVector<ControlMMIOWidget> widgets;SmallVector<ControlMMIORegion> regions;
  if(failed(validateFPGAManagedPlatformControl(circuit,control,transport,geometry,widgets,regions,error)))return failure();
  FPGAManagedStreamEngineParameters streams;
  if(failed(validateFPGAManagedStreamEngineBinding(circuit,transport,streams,error)))return failure();
  if(streams.peerToPeer)return reject("ordinary FPGA Cospike driver cannot use peer stream indices");
  auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if(!raw)return reject("FPGA Cospike headers need retained bridge identities");
  detail::DriverRoutes routes(circuit);std::string result;unsigned count=0;std::set<unsigned> allocated;
  SmallVector<CospikeControlEntry> controls;
  if(failed(discoverCospikeControls(circuit,controls,error)))return failure();
  auto info=control->getAttrOfType<DictionaryAttr>("goldengate.fpgaManagedControlRouting");
  auto sourceName=info?info.getAs<StringAttr>("sourceModule"):StringAttr{};
  auto bindings=info?info.getAs<ArrayAttr>("bindings"):ArrayAttr{};
  auto source=sourceName?routes.find(sourceName.getValue()):FModuleOp{};
  if(!source||!bindings)return reject("FPGA Cospike control has no allocated source and bindings");
  for(auto attr:raw) {
    auto bridge=dyn_cast<DictionaryAttr>(attr);
    if(!bridge||bridge.getAs<StringAttr>("class")!=AnnotationClasses::BridgeIO||
        bridge.getAs<StringAttr>("widgetClass")!="firechip.goldengateimplementations.CospikeBridgeModule")continue;
    if(count>=controls.size())return reject("FPGA Cospike driver lacks its empty control endpoint");
    const auto &entry=controls[count];
    if(entry.addressBits!=geometry.addressBits||entry.idBits!=geometry.idBits||
        failed(validateCospikeControlInput(circuit,source,entry,error)))return reject("FPGA Cospike empty control geometry or live route differs");
    auto region=llvm::find_if(regions,[&](auto r){return r.name==entry.widgetName.getValue();});
    if(region==regions.end()||region->size!=2)return reject("FPGA Cospike needs the original two-byte allocated region");
    unsigned controlMatches=0;
    for(auto a:bindings){auto row=dyn_cast<DictionaryAttr>(a);if(!row)return reject("malformed FPGA Cospike control binding");if(row.getAs<StringAttr>("name")!=entry.widgetName)continue;auto slave=row.getAs<IntegerAttr>("slave");if(!slave||slave.getInt()!=region-regions.begin()||row.getAs<StringAttr>("port")!=entry.portName)return reject("FPGA Cospike control binding differs from its allocated endpoint");++controlMatches;}
    if(controlMatches!=1)return reject("FPGA Cospike empty control is unbound or aliased");
    FModuleOp producer;
    if(failed(validateCospikeBridge(circuit,bridge,count,producer,error)))return failure();
    std::string name="COSPIKEBRIDGEMODULE_"+std::to_string(count)+"_to_cpu_stream";
    unsigned index=0,matches=0;
    for(auto [i,source]:llvm::enumerate(streams.sources))if(source.name==name) {
      if(source.depth!=6144||source.widthBytes!=64)return reject("FPGA Cospike source geometry differs from its original declaration");
      index=i;++matches;
    }
    auto port=routes.port(transport,"streams_"+std::to_string(index));
    if(matches!=1||!allocated.insert(index).second||!port||
        transport.getPortDirection(*port)!=Direction::In||transport.getPortType(*port)!=producer.getPortType(3))
      return reject("FPGA Cospike driver has a missing, aliased or mistyped stream allocation");
    bool connected=true;
    routes.flatten(producer.getPortType(3),getFieldRefFromValue(transport.getArgument(*port)),
        getFieldRefFromValue(producer.getArgument(3)),false,
        [&](circt::FieldRef dest,circt::FieldRef source){connected &= routes.trace(dest,source);});
    if(!connected)return reject("FPGA Cospike stream does not reach its original raw producer");
    std::string fragment;
    if(failed(renderCospikeConstructor(bridge.getAs<DictionaryAttr>("widgetConstructorKey"),count,index,fragment,error)))return failure();
    result+=fragment;++count;
  }
  if(!count)return reject("FPGA Cospike header has no original live bridge constructor");
  header=std::move(result);return success();
}
