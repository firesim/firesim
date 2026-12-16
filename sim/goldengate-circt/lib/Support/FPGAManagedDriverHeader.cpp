// See LICENSE for license details.
#include "goldengate/FPGAManagedDriverHeader.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/AssertionBridge.h"
#include "goldengate/AutoCounterBridge.h"
#include "goldengate/FIRRTLModuleEquivalence.h"
#include "FIRRTLDriverRoutes.h"
#include "goldengate/FPGAManagedControl.h"
#include "goldengate/FPGAManagedControlRouting.h"
#include "goldengate/FPGAManagedPrintHeader.h"
#include "goldengate/FPGAManagedStreamEngine.h"
#include "goldengate/FPGAManagedTracerVHeader.h"
#include "goldengate/FPGAManagedCospikeHeader.h"
#include "goldengate/FPGAManagedWidgetHeaders.h"
#include "goldengate/MetasimInterfaceHeader.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/OwningOpRef.h"
#include "mlir/IR/Verifier.h"
#include <map>
#include <optional>
#include <set>
using namespace mlir;
using namespace circt::firrtl;
namespace {
FModuleOp find(CircuitOp c,StringRef name) {
  for(auto module:c.getOps<FModuleOp>())if(module.getName()==name)return module;
  return {};
}
// Rebuild the native instrumentation definitions from retained constructors.
// Header metadata alone cannot establish that the live bank, AXI adapter and
// host still implement the ABI being published.
LogicalResult instrumentation(CircuitOp c,FModuleOp control,unsigned addressBits,
    unsigned idBits,bool assertions,unsigned count,
    ArrayRef<goldengate::ControlMMIORegion> regions,std::string &header,
    std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  SmallVector<FModuleOp> hosts,expected;
  if(failed(assertions?goldengate::discoverBoundAssertionBridgeHosts(c,hosts,error):
      goldengate::discoverBoundAutoCounterBridgeHosts(c,hosts,error)))return failure();
  if(hosts.size()!=count)return reject("FPGA instrumentation registry omits allocated constructors");
  OpBuilder b(c.getContext());OwningOpRef<ModuleOp> root=ModuleOp::create(c.getLoc());
  b.setInsertionPointToStart(root->getBody());
  auto scope=b.create<CircuitOp>(c.getLoc(),b.getStringAttr("InstrumentationDriverSeed"));
  scope->setAttr("rawAnnotations",c->getAttr("rawAnnotations"));
  b.setInsertionPointToEnd(scope.getBodyBlock());
  b.create<FModuleOp>(c.getLoc(),scope.getNameAttr(),
      ConventionAttr::get(c.getContext(),Convention::Internal),ArrayRef<PortInfo>{});
  if(failed(assertions?goldengate::materializeAssertionBridgeHosts(scope,addressBits,idBits,expected,error):
      goldengate::materializeAutoCounterBridgeHosts(scope,addressBits,idBits,expected,error)))return failure();
  if(failed(verify(*root))||expected.size()!=hosts.size())
    return reject("FPGA instrumentation constructor regeneration failed");
  goldengate::detail::DriverRoutes routes(c);
  auto info=control->getAttrOfType<DictionaryAttr>("goldengate.fpgaManagedControlRouting");
  auto sourceName=info?info.getAs<StringAttr>("sourceModule"):StringAttr{};
  auto bindings=info?info.getAs<ArrayAttr>("bindings"):ArrayAttr{};
  auto source=sourceName?find(c,sourceName.getValue()):FModuleOp{};
  if(!source||!bindings)return reject("FPGA instrumentation needs the actual complete control router");
  StringRef tag=assertions?"goldengate.assertionHost":"goldengate.autocounterHost";
  for(auto [i,host]:llvm::enumerate(hosts)) {
    auto canonical=expected[i];
    auto metadata=canonical->getAttrOfType<DictionaryAttr>(tag);
    // Binding keeps the original source target in host metadata while moving
    // BridgeIO.target to hBits. That historical identity is descriptive only;
    // preserve it on the private reference, with all executable IR and every
    // other constructor/geometry attribute still compared exactly.
    auto actualMetadata=host->getAttrOfType<DictionaryAttr>(tag);
    auto originalTarget=actualMetadata?actualMetadata.getAs<StringAttr>("bridgeTarget"):StringAttr{};
    if(!originalTarget)return reject("FPGA instrumentation lost its original source identity");
    NamedAttrList aligned(metadata);aligned.set("bridgeTarget",originalTarget);
    canonical->setAttr(tag,aligned.getDictionary(c.getContext()));
    if(!goldengate::haveEquivalentFIRRTLModuleDefinitions(host,canonical)||!routes.clocks(host))
      return reject("FPGA instrumentation host or host clock/reset differs from its implementation");
    for(StringRef key:{"bankModule","mcrModule"}) {
      auto name=metadata?metadata.getAs<StringAttr>(key):StringAttr{};
      auto actual=name?find(c,name.getValue()):FModuleOp{};
      auto reference=name?find(scope,name.getValue()):FModuleOp{};
      if(!assertions&&key=="bankModule"&&actual&&reference) {
        if(actual->getAttrOfType<StringAttr>("goldengate.bridgeTarget")!=originalTarget)
          return reject("FPGA counter bank lost the host's original source identity");
        reference->setAttr("goldengate.bridgeTarget",originalTarget);
      }
      if(!actual||!reference||!routes.clocks(actual)||
          !goldengate::haveEquivalentFIRRTLModuleDefinitions(actual,reference))
        return reject("FPGA instrumentation bank or MCR transport differs from its implementation: "+
            (name?name.getValue().str():std::string("<missing module>")));
    }
    std::string widget=(assertions?"AssertBridgeModule_":"AutoCounterBridgeModule_")+std::to_string(i);
    auto region=llvm::find_if(regions,[&](auto r){return r.name==widget;});
    if(region==regions.end())return reject("FPGA instrumentation has no allocated region");
    unsigned matches=0;
    for(auto attr:bindings) {
      auto row=dyn_cast<DictionaryAttr>(attr);
      if(!row||row.getAs<StringAttr>("name")!=widget)continue;
      auto port=row.getAs<StringAttr>("port");auto slave=row.getAs<IntegerAttr>("slave");
      if(!port||!slave||slave.getInt()!=region-regions.begin()||
          !routes.input(source,port.getValue(),host,7))
        return reject("FPGA instrumentation control route differs from its allocated bank");
      ++matches;
    }
    if(matches!=1)return reject("FPGA instrumentation control route is missing or ambiguous");
  }
  return assertions?goldengate::prepareAssertionBridgeHeader(c,hosts,regions,header,error):
      goldengate::prepareAutoCounterBridgeHeader(c,hosts,regions,header,error);
}
} // namespace
LogicalResult goldengate::prepareFPGAManagedDriverHeaders(CircuitOp c,
    StringRef boundary,FModuleOp control,FModuleOp engine,StringRef target,
    std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(!c||!control||control->getParentOp()!=c||(engine&&engine->getParentOp()!=c)||
      boundary.empty()||c.getName()!=boundary)
    return reject("FPGA driver publication needs the actual selected boundary, router and optional engine");
  if(target.empty()||target.contains('\0'))
    return reject("FPGA driver publication needs the original nonempty target name without NUL");
  auto raw=c->getAttrOfType<ArrayAttr>("rawAnnotations");
  if(!raw)return reject("FPGA driver publication needs retained annotations");
  DictionaryAttr previous;std::optional<unsigned> previousIndex;
  const std::set<std::string> owned{".const.vh",".partition.const.h",".peer2peer.const.yaml"};
  for(auto [i,attr]:llvm::enumerate(raw)) {
    auto row=dyn_cast<DictionaryAttr>(attr);
    auto cls=row?row.getAs<StringAttr>("class"):StringAttr{};
    if(!cls)return reject("FPGA driver publication needs well-formed annotation classes");
    if(cls!=AnnotationClasses::OutputFile)continue;
    auto suffix=row.getAs<StringAttr>("fileSuffix"),body=row.getAs<StringAttr>("body");
    if(!suffix||!body||row.get("target"))return reject("FPGA driver output annotations need string suffixes/bodies and no target");
    if(owned.count(suffix.getValue().str()))
      return reject("FPGA driver interface or peer-map output already exists");
    if(suffix!=".const.h")continue;
    if(previous)return reject("FPGA driver publication needs one unambiguous constructor header");
    previous=row;previousIndex=i;
    for(auto item:row)if(item.getName().getValue().starts_with("goldengate.")&&
        item.getName().getValue()!="goldengate.fpgaManagedStreamHeader")
      return reject("FPGA driver header already carries constructor/publication metadata");
  }
  FPGAManagedControlRouterOptions geometry;
  SmallVector<ControlMMIOWidget> widgets;SmallVector<ControlMMIORegion> regions;
  if(failed(validateFPGAManagedPlatformControl(c,control,engine,geometry,widgets,regions,error)))return failure();
  using Kind=FPGAManagedWidgetHeaderKind;
  const std::map<std::string,Kind> supported{
      {"SimulationMaster",Kind::SimulationMaster},{"ClockBridgeModule",Kind::ClockBridge},
      {"ResetPulseBridgeModule",Kind::ResetPulse},{"UARTBridgeModule",Kind::UART},
      {"PeekPokeBridgeModule",Kind::PeekPoke},{"BlockDevBridgeModule",Kind::BlockDev},
      {"LoadMemWidget",Kind::LoadMem},{"TSIBridgeModule",Kind::TSI},{"DMIBridgeModule",Kind::DMI},
      {"FASEDMemoryTimingModel",Kind::FASED},{"GroundTestBridgeModule",Kind::GroundTest}};
  SmallVector<Kind> selected;std::set<Kind> included;
  unsigned engines=0,prints=0,tracers=0,cospikes=0,assertions=0,counters=0;SmallVector<Attribute> names,driverless;
  OpBuilder b(c.getContext());
  for(auto widget:widgets) {
    auto [cls,index]=widget.name.rsplit('_');unsigned ordinal;
    if(index.getAsInteger(10,ordinal))return reject("FPGA driver widget has no constructor ordinal");
    names.push_back(b.getStringAttr(widget.name));
    if(cls=="GroundTestBridgeModule")driverless.push_back(b.getStringAttr(widget.name));
    if(cls=="FPGAManagedStreamEngine") {if(ordinal)return reject("unsupported FPGA engine ordinal");++engines;}
    else if(cls=="PrintBridgeModule")++prints;
    else if(cls=="TracerVBridgeModule")++tracers;
    else if(cls=="CospikeBridgeModule")++cospikes;
    else if(cls=="AssertBridgeModule")++assertions;
    else if(cls=="AutoCounterBridgeModule")++counters;
    else {
      auto found=supported.find(cls.str());
      if(found==supported.end())return reject("FPGA allocated widget has no complete driver emitter: "+widget.name.str());
      if(included.insert(found->second).second)selected.push_back(found->second);
    }
  }
  if(engines!=unsigned(bool(engine))||!included.count(Kind::SimulationMaster))
    return reject("FPGA driver publication needs the selected engine count and actual SimulationMaster");
  if(cospikes&&!engine)return reject("FPGA Cospike registry has no allocated source engine");
  // The complete widget ABI check handles every ordinal of a selected kind.
  // LoadMem must precede memory-using TSI constructors even if registration
  // order places this synthetic core widget after all retained bridges.
  if(included.count(Kind::LoadMem)) {
    selected.erase(llvm::find(selected,Kind::LoadMem));
    auto where=llvm::find_if(selected,[](Kind k){return k==Kind::TSI||k==Kind::DMI;});
    selected.insert(where,Kind::LoadMem);
  }
  // Recompute the engine fragment on a private copy. A preexisting engine-only
  // header is accepted only after exact byte/marker validation; arbitrary old
  // constructor text is never discarded to make publication succeed.
  OwningOpRef<CircuitOp> staged(cast<CircuitOp>(c->clone()));
  SmallVector<Attribute> rows(raw.begin(),raw.end());
  NamedAttrList seed;
  if(previous)seed=NamedAttrList(previous);
  seed.set("class",b.getStringAttr(AnnotationClasses::OutputFile));
  seed.set("fileSuffix",b.getStringAttr(".const.h"));seed.set("body",b.getStringAttr(""));
  seed.erase("goldengate.fpgaManagedStreamHeader");
  if(previousIndex)rows[*previousIndex]=seed.getDictionary(c.getContext());
  else {previousIndex=rows.size();rows.push_back(seed.getDictionary(c.getContext()));}
  staged->getOperation()->setAttr("rawAnnotations",b.getArrayAttr(rows));
  auto copyEngine=engine?find(*staged,engine.getName()):FModuleOp{};
  auto region=llvm::find_if(regions,[](auto r){return r.name=="FPGAManagedStreamEngine_0";});
  std::string streamHeader;
  if(engine&&(region==regions.end()||failed(prepareFPGAManagedStreamHeader(*staged,copyEngine,*region,0,streamHeader,error))))return failure();
  if(previous) {
    auto body=previous.getAs<StringAttr>("body");auto marker=previous.get("goldengate.fpgaManagedStreamHeader");
    if(body.getValue().empty()) {if(marker)return reject("empty FPGA driver seed carries a stale stream constructor marker");}
    else if(!engine||marker!=b.getBoolAttr(true)||body.getValue()!=streamHeader)
      return reject("existing FPGA driver header differs from its exact allocated engine fragment");
  }
  auto copyControl=find(*staged,control.getName());
  std::string nonstream,print,decoder,trace,cospike,assertionHeader,counterHeader;
  if(failed(prepareFPGAManagedWidgetHeaders(*staged,copyControl,copyEngine,selected,nonstream,error)))return failure();
  if(assertions&&failed(instrumentation(*staged,copyControl,geometry.addressBits,
      geometry.idBits,true,assertions,regions,assertionHeader,error)))return failure();
  if(counters&&failed(instrumentation(*staged,copyControl,geometry.addressBits,
      geometry.idBits,false,counters,regions,counterHeader,error)))return failure();
  if(prints) {
    auto owner=find(*staged,"GGPrintBridgeHostWrapper");
    auto bindings=owner?owner->getAttrOfType<ArrayAttr>("goldengate.printHostBindings"):ArrayAttr{};
    if(!bindings||bindings.size()!=prints)return reject("FPGA Print registry omits retained constructors");
    SmallVector<FModuleOp> hosts;
    for(auto attr:bindings) {
      auto row=dyn_cast<DictionaryAttr>(attr);auto name=row?row.getAs<StringAttr>("hostModule"):StringAttr{};
      auto host=name?find(*staged,name.getValue()):FModuleOp{};
      if(!host)return reject("FPGA Print registry names a missing native host");hosts.push_back(host);
    }
    if(failed(prepareFPGAManagedPrintHeaders(*staged,copyControl,copyEngine,hosts,print,decoder,error)))return failure();
    const StringRef include="#include \"print-bridge-decoders.h\"",pragma="#pragma once\n";
    auto at=print.find(include.str()),once=decoder.find(pragma.str());
    if(at==std::string::npos||once==std::string::npos)
      return reject("FPGA Print decoder/constructor include contract differs");
    decoder.erase(once,pragma.size());
    print.replace(at,include.size(),"#ifndef GOLDENGATE_PRINT_BRIDGE_DECODERS\n#define GOLDENGATE_PRINT_BRIDGE_DECODERS\n"+decoder+"#endif // GOLDENGATE_PRINT_BRIDGE_DECODERS");
  }
  if(tracers&&failed(prepareFPGAManagedTracerVHeader(*staged,copyControl,copyEngine,trace,error)))return failure();
  if(cospikes&&failed(prepareFPGAManagedCospikeHeader(*staged,copyControl,copyEngine,cospike,error)))return failure();
  MetasimInterfaceHeaders interface;
  if(failed(prepareFPGAManagedMetasimInterfaceHeaders(*staged,boundary,copyControl,copyEngine,target,interface,error)))return failure();
  StringRef pending="// Bridge constructor emission is still pending.\n";
  auto at=interface.driver.find(pending.str());
  if(at==std::string::npos)return reject("FPGA interface driver preamble differs");
  interface.driver.replace(at,pending.size(),"// Complete allocated ordinary FPGA-managed bridge registry.\n");
  // Publish only annotations after every native graph and ABI validator has
  // succeeded. All unrelated records and every original module stay intact.
  rows.assign(raw.begin(),raw.end());
  NamedAttrList output(previous?previous:seed.getDictionary(c.getContext()));
  output.set("body",b.getStringAttr(interface.driver+streamHeader+nonstream+print+trace+cospike+assertionHeader+counterHeader));
  if(engine)output.set("goldengate.fpgaManagedStreamHeader",b.getBoolAttr(true));
  else output.erase("goldengate.fpgaManagedStreamHeader");
  output.set("goldengate.fpgaManagedDriverHeader",b.getDictionaryAttr({
      b.getNamedAttr("boundary",b.getStringAttr(boundary)),
      b.getNamedAttr("name",b.getStringAttr(target)),
      b.getNamedAttr("widgets",b.getArrayAttr(names))}));
  if(!driverless.empty()) {
    NamedAttrList registry(cast<DictionaryAttr>(output.get("goldengate.fpgaManagedDriverHeader")));
    registry.set("driverlessWidgets",b.getArrayAttr(driverless));
    output.set("goldengate.fpgaManagedDriverHeader",registry.getDictionary(c.getContext()));
  }

  if(*previousIndex<rows.size())rows[*previousIndex]=output.getDictionary(c.getContext());
  else rows.push_back(output.getDictionary(c.getContext()));
  auto add=[&](StringRef suffix,StringRef body){rows.push_back(b.getDictionaryAttr({
      b.getNamedAttr("class",b.getStringAttr(AnnotationClasses::OutputFile)),
      b.getNamedAttr("fileSuffix",b.getStringAttr(suffix)),
      b.getNamedAttr("body",b.getStringAttr(body))}));};
  add(".const.vh",interface.verilog);add(".partition.const.h",interface.partition);
  add(".peer2peer.const.yaml","");
  c->setAttr("rawAnnotations",b.getArrayAttr(rows));return success();
}
