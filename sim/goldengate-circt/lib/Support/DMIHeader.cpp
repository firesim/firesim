// See LICENSE for license details.
#include "AllocatedWidgetHeaderControl.h"
#include "FIRRTLDriverRoutes.h"
#include "goldengate/DMIHeader.h"
#include "goldengate/DMIBridge.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/HostMemoryGeometry.h"
#include "goldengate/RegisterBankAXIAdapter.h"
#include "goldengate/FIRRTLModuleEquivalence.h"
#include "goldengate/TargetUtils.h"
#include "mlir/IR/BuiltinOps.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/ADT/APSInt.h"
using namespace mlir;
using namespace circt::firrtl;
using namespace goldengate;
namespace {
Type member(Type t,StringRef n) {
  auto b=dyn_cast_or_null<BundleType>(t);auto f=b?b.getElement(n):std::nullopt;return f?f->type:Type{};
}
LogicalResult memoryOffset(CircuitOp c,goldengate::detail::DriverRoutes &routes,StringAttr name,
    StringRef clockName,StringRef resetName,int64_t &result,std::string &error) {
  auto reject=[&](StringRef s){error=s.str();return failure();};
  unsigned bits;HostMemoryAllocation allocation;
  if(failed(getHostMemoryAddressBits(c,bits,error))||failed(getHostMemoryAllocation(c,bits,allocation,error)))return failure();
  auto region=llvm::find_if(allocation.regions,[&](auto &r){return r.name==name;});
  if(region==allocation.regions.end())return reject("DMI memory region is not in the retained FASED allocation");
  unsigned matches=0;
  for(auto module:c.getOps<FModuleOp>()) {
    if(!module.getName().starts_with("GGFASEDAddressTranslation"))continue;
    auto metadata=module->getAttrOfType<DictionaryAttr>("goldengate.memoryRegion");
    if(!metadata||metadata.getAs<StringAttr>("name")!=name)continue;
    SmallVector<InstanceOp> path;
    auto equal=[&](StringRef key,uint64_t n) {
      auto a=metadata.getAs<IntegerAttr>(key);return a&&!isa<BoolAttr>(a)&&a.getValue().getBitWidth()<=64&&uint64_t(a.getInt())==n;
    };
    if(!module.getName().starts_with("GGFASEDAddressTranslation")||module.getNumPorts()!=4||
       !routes.path(module,path)||path.empty()||!routes.clocks(module,clockName,resetName)||
       !equal("virtualBase",region->virtualBase)||!equal("virtualBound",region->virtualBound)||
       !equal("hostBase",region->hostBase)||!equal("offset",uint64_t(region->offset())))
      return reject("DMI driver memory offset differs from live FASED allocation and clocks");
    auto address=[&](Value v,unsigned port,StringRef channel) {
      for(StringRef n:{StringRef("addr"),StringRef("bits"),channel}) {
        auto field=v?v.getDefiningOp<SubfieldOp>():SubfieldOp{};
        if(!field||field.getFieldName()!=n)return false;v=field.getInput();
      }
      return v==module.getArgument(port);
    };
    for(StringRef channel:{StringRef("aw"),StringRef("ar")}) {
      auto in=dyn_cast_or_null<UIntType>(member(member(member(module.getPortType(2),channel),"bits"),"addr"));
      auto out=dyn_cast_or_null<UIntType>(member(member(member(module.getPortType(3),channel),"bits"),"addr"));
      if(!in||!out||!in.getWidth()||!out.getWidth()||!*in.getWidth()||!*out.getWidth()||*in.getWidth()>64||*out.getWidth()>64)
        return reject("DMI memory address translation has unsupported widths");
      unsigned drivers=0;
      for(auto connect:module.getOps<StrictConnectOp>())if(address(connect.getDest(),3,channel)) {
        auto slice=connect.getSrc().getDefiningOp<BitsPrimOp>();
        auto add=slice?slice.getInput().getDefiningOp<AddPrimOp>():AddPrimOp{};
        auto shift=add?add.getRhs().getDefiningOp<ConstantOp>():ConstantOp{};
        if(!slice||slice.getLo()!=0||slice.getHi()!=*out.getWidth()-1||!add||!address(add.getLhs(),2,channel)||!shift||
           shift.getValue().zextOrTrunc(*out.getWidth())!=APInt(*out.getWidth(),uint64_t(region->offset())))
          return reject("DMI driver offset differs from the actual AW/AR address arithmetic");
        ++drivers;
      }
      if(drivers!=1)return reject("DMI memory address translation has missing or ambiguous drivers");
    }
    ++matches;
  }
  if(matches!=region->constructors.size())return reject("DMI named memory region needs every original FASED translation");
  result=region->offset();return success();
}
LogicalResult prepare(CircuitOp c,const goldengate::detail::AllocatedWidgetHeaderControl *allocated,std::string &error) {
  auto reject=[&](StringRef s){error=s.str();return failure();};
  unsigned count;if(failed(getDMIBridgeCount(c,count,error)))return failure();
  auto raw=c->getAttrOfType<ArrayAttr>("rawAnnotations");DictionaryAttr output;unsigned outputIndex=0;
  if(!count||!raw)return reject("DMI header needs retained constructors and output annotations");
  SmallVector<DictionaryAttr> constructors;
  for(auto [i,attr]:llvm::enumerate(raw)) {
    auto row=dyn_cast<DictionaryAttr>(attr);auto cls=row?row.getAs<StringAttr>("class"):StringAttr{};
    if(!cls)return reject("malformed DMI header annotations");
    if(cls==AnnotationClasses::BridgeIO&&row.getAs<StringAttr>("widgetClass")=="firechip.goldengateimplementations.DMIBridgeModule")constructors.push_back(row);
    if(cls==AnnotationClasses::OutputFile&&row.getAs<StringAttr>("fileSuffix")==".const.h") {
      if(output)return reject("DMI header requires one constructor output");output=row;outputIndex=i;
    }
  }
  auto body=output?output.getAs<StringAttr>("body"):StringAttr{};
  auto loadmem=output?output.getAs<BoolAttr>("goldengate.loadMemHeader"):BoolAttr{};
  if(!body||output.get("goldengate.dmiHeader")||!loadmem||!loadmem.getValue())
    return reject("DMI header requires one fresh output and the original mandatory LoadMem driver reference");
  goldengate::detail::DriverRoutes routes(c);auto top=routes.find(c.getName());
  StringRef clockName=routes.port(top,"hostClock")?"hostClock":"clock",resetName=routes.port(top,"hostReset")?"hostReset":"reset";
  auto decoder=routes.find("GGControlAddressDecode");
  auto regions=allocated?allocated->regions:decoder?decoder->getAttrOfType<ArrayAttr>("goldengate.controlRegions"):ArrayAttr{};
  if(!regions)return reject("DMI driver requires actual allocated control regions");
  OpBuilder b(c.getContext());std::string additions;llvm::raw_string_ostream out(additions);
  for(unsigned i=0;i<count;++i) {
    auto bank=routes.find(indexedDMIName("GGDMIBridge",i)),adapter=routes.find(indexedDMIName("GGDMIMCRFile",i));
    auto key=constructors[i].getAs<DictionaryAttr>("widgetConstructorKey");SmallVector<InstanceOp> path;
    if(!bank||!adapter||!key||bank->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor")!=key||
       !routes.path(bank,path)||path.empty()||!routes.clocks(bank,clockName,resetName)||
       !routes.path(adapter,path)||path.empty()||!routes.clocks(adapter,clockName,resetName))return reject("DMI header needs its uniquely live widget, MCR transport and host clock/reset");
    auto target=constructors[i].getAs<StringAttr>("target");auto endpoint=target?resolveAnnotationTarget(c,target.getValue(),error):std::nullopt;
    if(!endpoint||endpoint->module!=bank||endpoint->port!=2||endpoint->fieldID!=0)return reject("DMI constructor does not identify its own live HostPort");
    OwningOpRef<ModuleOp> root=ModuleOp::create(c.getLoc());b.setInsertionPointToStart(root->getBody());
    auto seed=b.create<CircuitOp>(c.getLoc(),b.getStringAttr("DMIDriverSeed"));FModuleOp expected;
    if(failed(materializeDMIBridge(seed,key,bank.getName(),expected,error)))return failure();
    for(StringRef suffix:{StringRef(""),StringRef("_RequestQueue16"),StringRef("_ResponseQueue16")}) {
      auto actual=routes.find(bank.getName().str()+suffix.str());FModuleOp reference;
      for(auto m:seed.getOps<FModuleOp>())if(m.getName()==bank.getName().str()+suffix.str())reference=m;
      if(!actual||!reference||!routes.path(actual,path)||path.empty()||!haveEquivalentFIRRTLModuleDefinitions(actual,reference))
        return reject("DMI widget or queue differs from the original native implementation");
    }
    auto aw=dyn_cast_or_null<UIntType>(member(member(member(adapter.getPortType(2),"aw"),"bits"),"addr"));
    auto id=dyn_cast_or_null<UIntType>(member(member(member(adapter.getPortType(2),"aw"),"bits"),"id"));
    if(!aw||!id||!aw.getWidth()||!id.getWidth()||*aw.getWidth()<6||*aw.getWidth()>63||!*id.getWidth()||*id.getWidth()>64)
      return reject("DMI MCR control widths are unsupported");
    auto canonical=goldengate::detail::buildRegisterBankAXIAdapter(seed,12,*aw.getWidth(),*id.getWidth(),adapter.getName());
    if(!haveEquivalentFIRRTLModuleDefinitions(adapter,canonical)||!routes.decoded(adapter.getArgument(3),bank.getArgument(3)))
      return reject("DMI allocated transport or decoded lanes differ from its own twelve-word bank");
    auto controlPort=indexedDMIName("dmiBridge_ctrl",i);DictionaryAttr binding;
    if(allocated)binding=allocated->binding(controlPort);
    else {
      auto owner=routes.find(indexedDMIName("GGDMIBridgeBoundWrapper",i));
      auto slave=owner?owner->getAttrOfType<IntegerAttr>("goldengate.dmiSlave"):IntegerAttr{};
      auto sourceName=owner?owner->getAttrOfType<StringAttr>("goldengate.dmiControlSource"):StringAttr{};
      auto source=sourceName?routes.find(sourceName.getValue()):FModuleOp{};
      if(!slave||!source||!routes.path(owner,path)||path.empty()||!routes.input(source,controlPort,adapter,2))
        return reject("DMI F2 control binding does not reach its own actual transport");
      binding=b.getDictionaryAttr({b.getNamedAttr("slave",slave)});
    }
    auto slave=binding?binding.getAs<IntegerAttr>("slave"):IntegerAttr{};
    if(!slave||isa<BoolAttr>(slave)||slave.getValue().getBitWidth()>64||slave.getInt()<0||uint64_t(slave.getInt())>=regions.size())
      return reject("DMI driver has no allocated control slave");
    auto region=dyn_cast<DictionaryAttr>(regions[slave.getInt()]);
    auto start=region?region.getAs<IntegerAttr>("start"):IntegerAttr{},size=region?region.getAs<IntegerAttr>("size"):IntegerAttr{};
    if(!region||region.getAs<StringAttr>("name")!="DMIBridgeModule_"+std::to_string(i)||!start||!size||
       isa<BoolAttr>(start)||isa<BoolAttr>(size)||start.getValue().getBitWidth()>64||size.getValue().getBitWidth()>64||
       start.getValue().isNegative()||start.getValue().getActiveBits()>63||size.getInt()<48||start.getInt()%4||
       uint64_t(start.getInt())>=(uint64_t(1)<<*aw.getWidth())||uint64_t(size.getInt())>(uint64_t(1)<<*aw.getWidth())-start.getInt())
      return reject("DMI twelve-word driver region differs from its allocated instance");
    auto memory=key.getAs<StringAttr>("memoryRegionNameOpt");int64_t offset=0;
    if(memory&&failed(memoryOffset(c,routes,memory,clockName,resetName,offset,error)))return failure();
    auto registers=bank->getAttrOfType<ArrayAttr>("goldengate.mmioRegisters");
    if(!registers||registers.size()!=12)return reject("DMI driver requires the original twelve register addresses");
    out<<"\n#ifdef GET_INCLUDES\n#include \"bridges/dmibridge.h\"\n#endif // GET_INCLUDES\n#ifdef GET_SUBSTRUCT_CHECKS\n";
    for(auto [j,a]:llvm::enumerate(registers)) {
      auto name=cast<DictionaryAttr>(a).getAs<StringAttr>("name");
      out<<"static_assert(offsetof(DMIBRIDGEMODULE_struct, "<<name.getValue()<<") == "<<j<<" * sizeof(uint64_t), \"invalid "<<name.getValue()<<"\");\n";
    }
    out<<"static_assert(sizeof(DMIBRIDGEMODULE_struct) == 12 * sizeof(uint64_t), \"invalid structure\");\n#endif // DMIBRIDGEMODULE_checks\n#ifdef GET_BRIDGE_CONSTRUCTOR\nregistry.add_widget(new dmibridge_t(\n  simif,\n  registry.get_widget<loadmem_t>(),\nDMIBRIDGEMODULE_struct{\n";
    for(auto [j,a]:llvm::enumerate(registers))out<<"    ."<<cast<DictionaryAttr>(a).getAs<StringAttr>("name").getValue()<<" = "<<uint64_t(start.getInt())+4*j<<",\n";
    out<<"},\n  "<<i<<",\n  args,\n  "<<(memory?"true":"false")<<",\n  "<<offset<<"ULL\n));\n#endif // GET_BRIDGE_CONSTRUCTOR\n";
  }
  out.flush();NamedAttrList updated(output);updated.set("body",b.getStringAttr(body.getValue().str()+additions));updated.set("goldengate.dmiHeader",b.getBoolAttr(true));
  SmallVector<Attribute> annotations(raw.begin(),raw.end());annotations[outputIndex]=updated.getDictionary(c.getContext());c->setAttr("rawAnnotations",b.getArrayAttr(annotations));return success();
}
}
LogicalResult goldengate::prepareDMIHeader(CircuitOp c,std::string &error){return prepare(c,nullptr,error);}
LogicalResult goldengate::detail::prepareAllocatedDMIHeader(CircuitOp c,const AllocatedWidgetHeaderControl &control,std::string &error){return prepare(c,&control,error);}
