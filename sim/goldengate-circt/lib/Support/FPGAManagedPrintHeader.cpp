// See LICENSE for license details.
// PrintBridge.genHeader/Widget.genConstructor with FPGA-managed source indices.
#include "goldengate/FPGAManagedPrintHeader.h"
#include "goldengate/FPGAManagedControl.h"
#include "goldengate/FPGAManagedControlRouting.h"
#include "goldengate/FPGAManagedStreamEngine.h"
#include "goldengate/FIRRTLModuleEquivalence.h"
#include "goldengate/PrintBridgeHeader.h"
#include "goldengate/PrintBridgePayload.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/OperationSupport.h"
#include "mlir/IR/Verifier.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/Support/raw_ostream.h"
#include <functional>
using namespace mlir;using namespace circt::firrtl;
namespace {
FModuleOp find(CircuitOp c,StringRef name){for(auto m:c.getOps<FModuleOp>())if(m.getName()==name)return m;return {};}
bool equivalent(FModuleOp actual,FModuleOp expected){return goldengate::haveEquivalentFIRRTLModuleDefinitions(actual,expected);}
LogicalResult validatePrintControl(CircuitOp c,FModuleOp host,FModuleOp config,
    unsigned addressBits,unsigned idBits,StringRef mcrName,std::string &error){
  auto reject=[&](StringRef why){error=why.str();return failure();};
  auto metadata=config->getAttrOfType<DictionaryAttr>("goldengate.printStreamConfig");auto streamName=metadata?metadata.getAs<StringAttr>("streamModule"):StringAttr{};
  if(!streamName)return reject("FPGA Print driver needs the actual stream configuration definition");
  auto *ctx=c.getContext();OpBuilder b(ctx);auto loc=c.getLoc();auto root=OwningOpRef<ModuleOp>(ModuleOp::create(loc));b.setInsertionPointToStart(root->getBody());auto scope=b.create<CircuitOp>(loc,b.getStringAttr("PrintDriverValidationSeed"));scope->setAttr("rawAnnotations",b.getArrayAttr({}));b.setInsertionPointToEnd(scope.getBodyBlock());b.create<FModuleOp>(loc,b.getStringAttr("PrintDriverValidationSeed"),ConventionAttr::get(ctx,Convention::Internal),ArrayRef<PortInfo>{});
  llvm::StringSet<> done,active;
  std::function<LogicalResult(StringRef)> clone=[&](StringRef name){
    if(done.contains(name))return success();if(!active.insert(name).second)return reject("FPGA Print driver stream dependencies are recursive");FModuleLike source;for(auto m:c.getOps<FModuleLike>())if(m.getModuleName()==name)source=m;
    if(!source||name==scope.getName())return reject("FPGA Print driver stream dependency is missing or collides");auto result=success();source->walk([&](InstanceOp i){if(succeeded(result))result=clone(i.getModuleName());});if(failed(result))return failure();scope.getBodyBlock()->push_back(source->clone());active.erase(name);done.insert(name);return success();
  };
  if(failed(clone(streamName.getValue())))return failure();auto stream=find(scope,streamName.getValue());SmallVector<FModuleOp> configs;
  if(failed(goldengate::materializePrintBridgeStreamConfigs(scope,{stream},configs,error)))return failure();
  if(configs.size()!=1)return reject("FPGA Print driver configuration regeneration is incomplete");auto expectedConfig=configs[0];expectedConfig.setName(config.getName());
  if(!equivalent(config,expectedConfig))return reject("FPGA Print configuration storage or MCR register wiring differs from its implemented ABI");
  FModuleOp expectedHost;if(failed(goldengate::materializePrintBridgeStreamAXI(scope,expectedConfig,addressBits,idBits,host.getName(),mcrName,expectedHost,error)))return failure();
  NamedAttrList expectedInfo(expectedConfig->getAttrOfType<DictionaryAttr>("goldengate.printStreamConfig"));expectedInfo.set("configModule",b.getStringAttr(config.getName()));expectedInfo.set("mcrModule",b.getStringAttr(mcrName));expectedInfo.set("addressBits",b.getI64IntegerAttr(addressBits));expectedInfo.set("idBits",b.getI64IntegerAttr(idBits));expectedInfo.set("sourceQueueDepth",b.getI64IntegerAttr(6144));expectedInfo.set("widthBytes",b.getI64IntegerAttr(64));expectedHost->setAttr("goldengate.printHost",expectedInfo.getDictionary(ctx));
  auto actualMCR=find(c,mcrName),expectedMCR=find(scope,mcrName);
  if(failed(verify(*root))||!actualMCR||!equivalent(host,expectedHost)||!equivalent(actualMCR,expectedMCR))return reject("FPGA Print host/control transport differs from its complete implemented definition");
  return success();
}
}
LogicalResult goldengate::prepareFPGAManagedPrintHeaders(CircuitOp c,FModuleOp wrapper,
    FModuleOp engine,ArrayRef<FModuleOp> hosts,std::string &allocatedHeader,
    std::string &decoderHeader,std::string &error){
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(hosts.empty())return reject("FPGA Print headers need a nonempty complete raw Print host list");
  if(failed(validateFPGAManagedControlRouting(c,wrapper,false,error)))return failure();
  FPGAManagedStreamEngineParameters streams;
  if(failed(validateFPGAManagedStreamEngineBinding(c,engine,streams,error)))return failure();
  if(streams.peerToPeer)return reject("ordinary FPGA Print headers cannot use peer-FPGA stream indices");
  SmallVector<ControlMMIOWidget> widgets;SmallVector<ControlMMIORegion> regions;
  if(failed(allocateFPGAManagedControlMMIORegions(c,engine,streams.controlAddressBits,widgets,regions,error)))return failure();
  auto binding=wrapper->getAttrOfType<DictionaryAttr>("goldengate.fpgaManagedControlRouting");
  auto routerName=binding.getAs<StringAttr>("routerModule");auto router=find(c,routerName.getValue());
  FPGAManagedControlRouterOptions routerOptions;SmallVector<ControlMMIORegion> actual;
  if(failed(validateFPGAManagedControlRouter(c,router,routerOptions,actual,error)))return failure();
  if(routerOptions.addressBits!=streams.controlAddressBits||routerOptions.idBits!=streams.controlIDBits||actual.size()!=regions.size())return reject("FPGA Print driver router geometry differs from engine and complete allocation");
  for(unsigned i=0;i<regions.size();++i)if(actual[i].name!=regions[i].name||actual[i].start!=regions[i].start||actual[i].size!=regions[i].size)return reject("FPGA Print driver regions differ from actual global router allocation");
  auto bound=find(c,"GGPrintBridgeHostWrapper");auto catalog=bound?bound->getAttrOfType<ArrayAttr>("goldengate.printHostBindings"):ArrayAttr{};
  auto routes=binding.getAs<ArrayAttr>("bindings");
  if(!catalog||catalog.size()!=hosts.size())return reject("FPGA Print headers require every constructor-ordered live host");
  std::string decoders;if(failed(preparePrintBridgeDecoderHeader(c,hosts,decoders,error)))return failure();
  struct Plan{unsigned index,stream;uint64_t base;};SmallVector<Plan> plans;llvm::StringSet<> used;
  const StringRef fields[]{"startCycleL","startCycleH","endCycleL","endCycleH","doneInit","flushNarrowPacket"};
  for(auto [i,item]:llvm::enumerate(hosts)){
    FModuleOp host=item;
    auto row=dyn_cast<DictionaryAttr>(catalog[i]);auto name=row?row.getAs<StringAttr>("widgetName"):StringAttr{},module=row?row.getAs<StringAttr>("hostModule"):StringAttr{},control=row?row.getAs<StringAttr>("controlPort"):StringAttr{};
    auto info=host?host->getAttrOfType<DictionaryAttr>("goldengate.printHost"):DictionaryAttr{};auto configName=info?info.getAs<StringAttr>("configModule"):StringAttr{},mcrName=info?info.getAs<StringAttr>("mcrModule"):StringAttr{};
    if(!host||host->getParentOp()!=c||host.getNumPorts()!=12||!module||module!=host.getName()||!name||name.getValue()!="PrintBridgeModule_"+std::to_string(i)||!control||!configName||!mcrName||!used.insert(host.getName()).second)return reject("FPGA Print driver host order or identity differs from its raw live registry");
    auto config=find(c,configName.getValue());ControlMMIOWidget descriptor;
    if(!config)return reject("FPGA Print driver configuration module is missing");
    if(failed(validatePrintControl(c,host,config,streams.controlAddressBits,streams.controlIDBits,mcrName.getValue(),error)))return failure();
    if(failed(deriveControlMMIOWidget(c,name.getValue(),mcrName.getValue(),{configName.getValue()},descriptor,error)))return failure();
    if(descriptor.registerCount!=6)return reject("FPGA Print driver needs six implemented register words");
    auto registers=config->getAttrOfType<ArrayAttr>("goldengate.mmioRegisters");
    for(auto attr:registers){auto reg=cast<DictionaryAttr>(attr);unsigned word=reg.getAs<IntegerAttr>("offset").getInt()/4;if(word>=6||reg.getAs<StringAttr>("name")!=fields[word]||!reg.getAs<BoolAttr>("readable").getValue()||!reg.getAs<BoolAttr>("writeable").getValue())return reject("FPGA Print driver register ABI or permissions differ");}
    auto region=llvm::find_if(regions,[&](auto r){return r.name==name.getValue();});if(region==regions.end())return reject("FPGA Print driver has no allocated region");
    unsigned slave=region-regions.begin(),matches=0;
    for(auto attr:routes){auto route=cast<DictionaryAttr>(attr);if(route.getAs<StringAttr>("name")!=name)continue;if(route.getAs<StringAttr>("port")!=control||route.getAs<IntegerAttr>("slave").getInt()!=slave)return reject("FPGA Print driver control route differs from allocated bank");++matches;}
    if(matches!=1)return reject("FPGA Print driver control bank is not bound to its allocated router slave");
    std::string streamName=StringRef(name.getValue()).upper()+"_to_cpu_stream";std::optional<unsigned> index;
    for(auto [j,s]:llvm::enumerate(streams.sources))if(s.name==streamName){if(index||s.widthBytes!=64||s.depth!=6144)return reject("FPGA Print driver stream identity or capacity is ambiguous");index=j;}
    if(!index)return reject("FPGA Print driver has no ordinary engine source");
    plans.push_back({unsigned(i),*index,region->start});
  }
  std::string snippet;llvm::raw_string_ostream out(snippet);
  out<<"// Allocated ordinary FPGA-managed Print bridges.\n#ifdef GET_INCLUDES\n#include <cstddef>\n#include <cstdint>\n#include \"print-bridge-decoders.h\"\n#endif // GET_INCLUDES\n#ifdef GET_SUBSTRUCT_CHECKS\n";
  for(auto [i,field]:llvm::enumerate(fields))out<<"static_assert(offsetof(PRINTBRIDGEMODULE_struct, "<<field<<") == "<<i<<" * sizeof(uint64_t), \"invalid "<<field<<"\");\n";
  out<<"static_assert(sizeof(PRINTBRIDGEMODULE_struct) == 6 * sizeof(uint64_t), \"invalid structure\");\n#endif // GET_SUBSTRUCT_CHECKS\n#ifdef GET_BRIDGE_CONSTRUCTOR\n";
  for(auto plan:plans){out<<"registry.add_widget(goldengate_print::make_print_bridge_"<<plan.index<<"(simif, *registry.get_stream_engine(), PRINTBRIDGEMODULE_struct{\n";for(auto [i,field]:llvm::enumerate(fields))out<<"  /* "<<field<<" */ "<<plan.base+4*i<<"ULL,\n";out<<"}, "<<plan.index<<"U, args, "<<plan.stream<<"U).release());\n";}
  out<<"#endif // GET_BRIDGE_CONSTRUCTOR\n";out.flush();allocatedHeader=std::move(snippet);decoderHeader=std::move(decoders);return success();
}
