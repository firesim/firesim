// See LICENSE for license details.
// Oracle: VitisShim.scala, xilinx/{Clocking,ResetSynchronizer,AXI4Crossing}
// and AXI4NastiAssigner.toNasti. Vendor IP retains its real pin schema and TCL.
#include "goldengate/VitisShim.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/HostMemoryGeometry.h"
#include "goldengate/RetainedAnnotationLiterals.h"
#include "../Support/MetasimHeaderFormatting.h"
#include "mlir/IR/Builders.h"
#include <functional>
#include <initializer_list>
#include <map>
#include <set>
using namespace mlir;
using namespace circt::firrtl;
namespace {
using Contract=std::map<std::string,std::pair<unsigned,bool>>;
bool flatten(Type t,std::string path,bool input,Contract &out) {
  if(auto xs=dyn_cast<BundleType>(t)) {
    for(auto f:xs.getElements())if(!flatten(f.type,path+"."+f.name.str(),input!=f.isFlip,out))return false;
    return true;
  }
  auto u=dyn_cast<UIntType>(t);
  return u&&u.getWidth()&&*u.getWidth()&&out.emplace(path,std::make_pair(*u.getWidth(),input)).second;
}
Contract expected(bool master,bool nasti,unsigned address,unsigned data,unsigned id) {
  Contract out;
  auto token=[&](StringRef ch,ArrayRef<std::pair<StringRef,unsigned>> fields) {
    bool request=ch=="aw"||ch=="w"||ch=="ar",input=request!=master;
    auto base="."+ch.str();out[base+".ready"]={1,!input};out[base+".valid"]={1,input};
    for(auto [name,width]:fields)out[base+".bits."+name.str()]={width,input};
    if(nasti)out[base+".bits.user"]={1,input};
    if(nasti&&(ch=="aw"||ch=="ar"))out[base+".bits.region"]={4,input};
    if(nasti&&ch=="w")out[base+".bits.id"]={id,input};
  };
  for(StringRef ch:{"aw","ar"})token(ch,{{"id",id},{"addr",address},{"len",8},{"size",3},{"burst",2},{"lock",1},{"cache",4},{"prot",3},{"qos",4}});
  token("w",{{"data",data},{"strb",data/8},{"last",1}});
  token("b",{{"id",id},{"resp",2}});token("r",{{"id",id},{"data",data},{"resp",2},{"last",1}});return out;
}
bool bus(PortInfo p,bool master,bool nasti,goldengate::detail::AXIConfig &cfg) {
  Contract actual;
  return goldengate::detail::analyzeAXI(p,master,cfg)&&
      flatten(p.type,"",p.direction==Direction::In,actual)&&
      actual==expected(master,nasti,cfg.addr,cfg.data,cfg.id);
}
std::string converterTCL(StringRef name,bool lite,unsigned address,unsigned data,unsigned id) {
  std::string text;llvm::raw_string_ostream out(text);
  out<<"create_ip -name axi_clock_converter \\\n"
       "          -vendor xilinx.com \\\n"
       "          -library ip \\\n"
       "          -version 2.1 \\\n"
       "          -module_name "<<name<<"\n\n"
       "set_property -dict [list CONFIG.PROTOCOL {"<<(lite?"AXI4LITE":"AXI4")<<"} \\\n";
  for(auto [key,value]:std::initializer_list<std::pair<StringRef,unsigned>>{{"ADDR_WIDTH",address},{"SYNCHRONIZATION_STAGES",3},{"DATA_WIDTH",data},{"ID_WIDTH",id},{"AWUSER_WIDTH",0},{"ARUSER_WIDTH",0},{"RUSER_WIDTH",0},{"WUSER_WIDTH",0},{"BUSER_WIDTH",0}})
    out<<"                         CONFIG."<<key<<" {"<<value<<(key=="BUSER_WIDTH"?"}] \\\n":"} \\\n");
  out<<"             [get_ips "<<name<<"]\n";return out.str();
}
constexpr StringLiteral clockTCL=R"(
create_ip -name clk_wiz \
          -vendor xilinx.com \
          -library ip \
          -version 6.0 \
          -module_name firesim_clocking

set_property -dict [list CONFIG.USE_PHASE_ALIGNMENT {false} \
                         CONFIG.PRIM_SOURCE {No_buffer} \
                         CONFIG.PRIM_IN_FREQ {300.00} \
                         CONFIG.CLKOUT1_REQUESTED_OUT_FREQ $frequency \
                         CONFIG.CLKOUT1_DRIVES {Buffer}] \
             [get_ips firesim_clocking]
)";
} // namespace
LogicalResult goldengate::assembleVitisShim(CircuitOp c,std::string &error) {
  auto reject=[&](StringRef why){error=why.str();return failure();};
  if(!c||c.getName()!="FPGATop")return reject("Vitis requires the actual FPGATop circuit boundary");
  FModuleOp inner;std::set<std::string> reserved{"VitisShim","firesim_clocking","xpm_cdc_sync_rst","ctrl_cdc","host_mem_cdc"};
  for(auto m:c.getOps<FModuleLike>()) {
    if(reserved.count(m.getModuleName().str()))return reject("Vitis requires free shim and vendor IP module identities");
    if(m.getModuleName()=="FPGATop")inner=dyn_cast<FModuleOp>(m.getOperation());
    if(auto ext=dyn_cast<FExtModuleOp>(m.getOperation());ext&&ext.getDefnameAttr()&&reserved.count(ext.getDefnameAttr().getValue().str()))
      return reject("Vitis vendor IP defname collides with an existing external module");
  }
  if(!inner)return reject("Vitis needs a concrete FPGATop");
  bool used=false;c.walk([&](InstanceOp i){used|=i.getModuleName()=="FPGATop";});
  if(used)return reject("Vitis requires an uninstantiated FPGATop");
  HostMemoryPlatformGeometry memory;bool hasMemory;
  if(failed(getHostMemoryEnabled(c,hasMemory,error))||failed(getHostMemoryPlatformGeometry(c,memory,error)))return failure();
  if(memory.channels!=1||memory.connectedChannels!=(hasMemory?1u:0u))
    return reject("Vitis source exposes one physical host memory channel");
  std::map<std::string,unsigned> ports;detail::AXIConfig ctrl{},dma{};
  for(auto [i,p]:llvm::enumerate(inner.getPorts())) {
    auto name=p.name.getValue();if(!ports.emplace(name.str(),i).second)return reject("duplicate Vitis FPGATop port");
    if(name=="clock") {if(p.direction!=Direction::In||!isa<ClockType>(p.type))return reject("invalid Vitis host clock");}
    else if(name=="reset") {auto t=dyn_cast<UIntType>(p.type);if(p.direction!=Direction::In||!t||t.getWidth()!=1)return reject("invalid Vitis synchronous host reset");}
    else if(name=="ctrl") {if(!bus(p,false,true,ctrl)||ctrl.addr>64||ctrl.id>32||(ctrl.data!=32&&ctrl.data!=64))return reject("invalid Vitis Nasti AXI4-Lite control boundary");}
    else if(name=="mem_0") {detail::AXIConfig cfg{};if(!hasMemory||!bus(p,true,false,cfg)||cfg.addr!=memory.addressBits||cfg.id!=memory.idBits||cfg.data!=64)return reject("Vitis memory differs from the negotiated physical geometry");}
    else if(name=="fpga_managed_axi4") {if(!bus(p,true,false,dma))return reject("invalid Vitis FPGA-managed tieoff boundary");}
    else return reject("unsupported Vitis endpoint (CPU-managed, QSFP or additional memory)");
  }
  for(StringRef name:{"clock","reset","ctrl"})if(!ports.count(name.str()))return reject("missing Vitis FPGATop clock/reset/control port");
  if(ports.count("mem_0")!=unsigned(hasMemory))return reject("Vitis memory selection disagrees with its actual boundary");
  auto raw=c->getAttrOfType<ArrayAttr>("rawAnnotations");if(!raw)return reject("Vitis requires retained platform annotations");
  const std::set<std::string> suffixes{".defines.vh",".env.tcl",".firesim_clocking.ipgen.tcl",".ctrl_cdc.ipgen.tcl",".host_mem_cdc.ipgen.tcl"};
  unsigned clocks=0;
  for(auto attr:raw) {
    auto row=dyn_cast<DictionaryAttr>(attr);auto cls=row?row.getAs<StringAttr>("class"):StringAttr{};
    if(!cls)return reject("malformed Vitis retained annotation");
    if(cls==AnnotationClasses::XDCPaths)return reject("Vitis XDC circuit paths already exist");
    if(cls==AnnotationClasses::OutputFile)if(auto suffix=row.getAs<StringAttr>("fileSuffix");suffix&&suffixes.count(suffix.getValue().str()))return reject("Vitis IP or platform collateral already exists");
    if(cls==AnnotationClasses::HostClockSource) {
      if(row.getAs<StringAttr>("target")!="~FPGATop|FPGATop>clock")return reject("invalid Vitis host clock source");++clocks;
    }
  }
  if(clocks!=1)return reject("Vitis requires one retained FPGATop host clock source");
  // All rejection paths precede mutation. Every old module body is preserved.
  auto *ctx=c.getContext();OpBuilder b(ctx);auto loc=c.getLoc();
  auto u=[&](unsigned n){return UIntType::get(ctx,n);};
  auto clock=ClockType::get(ctx);auto reset=AsyncResetType::get(ctx);
  auto flat=[&](unsigned address,unsigned data,unsigned id,bool lite) {
    SmallVector<BundleType::BundleElement> xs;
    auto add=[&](StringRef name,unsigned width,bool input=false){xs.push_back({b.getStringAttr(name),input,u(width)});};
    for(StringRef ch:{"aw","ar"}) {
      if(!lite)add(ch.str()+"id",id);add(ch.str()+"addr",address);
      if(!lite)for(auto [name,width]:std::initializer_list<std::pair<StringRef,unsigned>>{{"len",8},{"size",3},{"burst",2},{"lock",1},{"cache",4}})add(ch.str()+name.str(),width);
      add(ch.str()+"prot",3);if(!lite)add(ch.str()+"qos",4);
      add(ch.str()+"valid",1);add(ch.str()+"ready",1,true);
      if(ch=="aw") {
        add("wdata",data);add("wstrb",data/8);if(!lite)add("wlast",1);add("wvalid",1);add("wready",1,true);
        if(!lite)add("bid",id,true);add("bresp",2,true);add("bvalid",1,true);add("bready",1);
      }
    }
    if(!lite)add("rid",id,true);add("rdata",data,true);add("rresp",2,true);if(!lite)add("rlast",1,true);add("rvalid",1,true);add("rready",1);
    return BundleType::get(ctx,xs);
  };
  auto ctrlFlat=flat(ctrl.addr,ctrl.data,ctrl.id,true),memFlat=flat(64,64,memory.idBits,false);
  b.setInsertionPointToEnd(c.getBodyBlock());
  auto mmcm=b.create<FExtModuleOp>(loc,b.getStringAttr("firesim_clocking"),ConventionAttr::get(ctx,Convention::Scalarized),ArrayRef<PortInfo>{{b.getStringAttr("clk_in1"),clock,Direction::In},{b.getStringAttr("clk_out1"),clock,Direction::Out},{b.getStringAttr("reset"),reset,Direction::In},{b.getStringAttr("locked"),u(1),Direction::Out}},"firesim_clocking");
  auto sync=b.create<FExtModuleOp>(loc,b.getStringAttr("xpm_cdc_sync_rst"),ConventionAttr::get(ctx,Convention::Scalarized),ArrayRef<PortInfo>{{b.getStringAttr("dest_clk"),clock,Direction::In},{b.getStringAttr("dest_rst"),u(1),Direction::Out},{b.getStringAttr("src_rst"),u(1),Direction::In}},"xpm_cdc_sync_rst");
  SmallVector<Attribute> parameters;for(auto [name,value]:std::initializer_list<std::pair<StringRef,unsigned>>{{"DEST_SYNC_FF",4},{"INIT",1},{"INIT_SYNC_FF",1}})parameters.push_back(ParamDeclAttr::get(ctx,b.getStringAttr(name),IntegerType::get(ctx,32,IntegerType::Unsigned),IntegerAttr::get(IntegerType::get(ctx,32,IntegerType::Unsigned),value)));sync.setParametersAttr(b.getArrayAttr(parameters));
  auto converter=[&](StringRef name,BundleType type) {
    b.setInsertionPointToEnd(c.getBodyBlock());
    return b.create<FExtModuleOp>(loc,b.getStringAttr(name),ConventionAttr::get(ctx,Convention::Scalarized),ArrayRef<PortInfo>{{b.getStringAttr("s_axi_aclk"),clock,Direction::In},{b.getStringAttr("s_axi_aresetn"),reset,Direction::In},{b.getStringAttr("s_axi"),type,Direction::In},{b.getStringAttr("m_axi_aclk"),clock,Direction::In},{b.getStringAttr("m_axi_aresetn"),reset,Direction::In},{b.getStringAttr("m_axi"),type,Direction::Out}},name);
  };
  auto control=converter("ctrl_cdc",ctrlFlat);FExtModuleOp mem;if(hasMemory)mem=converter("host_mem_cdc",memFlat);
  b.setInsertionPointToEnd(c.getBodyBlock());
  auto shim=b.create<FModuleOp>(loc,b.getStringAttr("VitisShim"),inner.getConventionAttr(),ArrayRef<PortInfo>{{b.getStringAttr("ap_rst_n"),reset,Direction::In},{b.getStringAttr("ap_clk"),clock,Direction::In},{b.getStringAttr("s_axi_lite"),ctrlFlat,Direction::In},{b.getStringAttr("host_mem_0"),memFlat,Direction::Out}});
  b.setInsertionPointToStart(shim.getBodyBlock());auto top=b.create<InstanceOp>(loc,inner,"top");
  auto f=[&](Value v,StringRef name)->Value{return b.create<SubfieldOp>(loc,v,name);};
  auto k=[&](unsigned width,uint64_t value)->Value{return b.create<ConstantOp>(loc,u(width),APInt(width,value));};
  auto connect=[&](Value d,Value s){b.create<ConnectOp>(loc,d,s);};
  auto child=[&](StringRef name)->Value{return top.getResult(ports.at(name.str()));};
  auto invalid=[&](Value d){connect(d,b.create<InvalidValueOp>(loc,d.getType()));};
  auto invert=[&](Value v)->Value{return b.create<NotPrimOp>(loc,v);};
  auto async=[&](Value v)->Value{return b.create<AsAsyncResetPrimOp>(loc,v);};
  auto apN=shim.getArgument(0),apClock=shim.getArgument(1);
  Value apReset=invert(b.create<AsUIntPrimOp>(loc,apN));
  auto pll=b.create<InstanceOp>(loc,mmcm,"firesimMMCM");connect(pll.getResult(0),apClock);connect(pll.getResult(2),async(apReset));
  auto synchronizer=b.create<InstanceOp>(loc,sync,"hostSyncReset_xpm_sync");
  Value hostClock=pll.getResult(1),hostReset=synchronizer.getResult(1);
  connect(synchronizer.getResult(0),hostClock);connect(synchronizer.getResult(2),b.create<OrPrimOp>(loc,apReset,invert(pll.getResult(3))));
  connect(child("clock"),hostClock);connect(child("reset"),hostReset);
  auto ctrlCDC=b.create<InstanceOp>(loc,control,"ctrl_cdc");
  connect(ctrlCDC.getResult(0),apClock);connect(ctrlCDC.getResult(1),async(invert(apReset)));connect(ctrlCDC.getResult(2),shim.getArgument(2));
  connect(ctrlCDC.getResult(3),hostClock);connect(ctrlCDC.getResult(4),async(invert(hostReset)));
  auto nasti=child("ctrl"),axi=ctrlCDC.getResult(5);
  for(StringRef channel:{"aw","w","ar","b","r"}) {
    bool request=channel=="aw"||channel=="w"||channel=="ar";auto n=f(nasti,channel);
    for(StringRef handshake:{"valid","ready"}) {
      bool drive=(handshake=="valid")==request;auto a=f(axi,channel.str()+handshake.str()),v=f(n,handshake);connect(drive?v:a,drive?a:v);
    }
    auto bits=f(n,"bits");auto type=cast<BundleType>(bits.getType());
    for(auto field:type.getElements()) {
      auto name=field.name.getValue();auto value=f(bits,name);unsigned width=*cast<UIntType>(field.type).getWidth();
      if(!request) {if(name!="id"&&name!="user"&&name!="last")connect(f(axi,channel.str()+name.str()),value);continue;}
      if(name=="user"||(channel=="w"&&name=="id"))invalid(value);
      else if(name=="id"||name=="len"||name=="lock"||name=="cache"||name=="qos"||name=="region")connect(value,k(width,0));
      else if(name=="burst"||name=="last")connect(value,k(width,1));
      else if(name=="size")connect(value,k(width,llvm::Log2_32(ctrl.data/8)));
      else connect(value,f(axi,channel.str()+name.str()));
    }
  }
  Value r=f(nasti,"r");auto permitted=b.create<OrPrimOp>(loc,invert(f(r,"valid")),f(f(r,"bits"),"last"));
  b.create<AssertOp>(loc,hostClock,permitted,invert(hostReset),"Assertion failed",ValueRange{},"");
  auto memPort=shim.getArgument(3);
  if(hasMemory) {
    auto cdc=b.create<InstanceOp>(loc,mem,"host_mem_cdc");connect(cdc.getResult(0),hostClock);connect(cdc.getResult(1),async(invert(hostReset)));connect(cdc.getResult(3),apClock);connect(cdc.getResult(4),apN);connect(memPort,cdc.getResult(5));
    Value standard=child("mem_0"),physical=cdc.getResult(2);
    for(auto field:memFlat.getElements()) {
      auto name=field.name.getValue();StringRef ch=name.take_front(name.starts_with("aw")||name.starts_with("ar")?2:1);auto leaf=name.drop_front(ch.size());auto token=f(standard,ch);Value v=(leaf=="valid"||leaf=="ready")?f(token,leaf):f(f(token,"bits"),leaf);auto external=f(physical,name);
      if(leaf=="addr") {auto padded=b.create<PadPrimOp>(loc,v,64);Value sum=b.create<AddPrimOp>(loc,k(64,0x4000000000ULL),padded);connect(external,b.create<BitsPrimOp>(loc,sum,63,0));}
      else if(leaf=="cache")connect(external,k(4,2));
      else connect(field.isFlip?v:external,field.isFlip?external:v);
    }
  } else {
    for(auto field:memFlat.getElements())if(!field.isFlip) {auto value=f(memPort,field.name.getValue());if(field.name.getValue().ends_with("valid")||field.name.getValue().ends_with("ready"))connect(value,k(1,0));else invalid(value);}
  }
  if(ports.count("fpga_managed_axi4")) {
    auto fpga=child("fpga_managed_axi4");for(StringRef channel:{"aw","w","ar","b","r"}) {
      auto token=f(fpga,channel);bool response=channel=="b"||channel=="r";connect(f(token,response?"valid":"ready"),k(1,0));if(response)invalid(f(token,"bits"));
    }
  }
  std::function<Attribute(Attribute)> retarget=[&](Attribute attr)->Attribute {
    if(auto text=dyn_cast<StringAttr>(attr)) {auto s=text.getValue();if(s=="~FPGATop")return b.getStringAttr("~VitisShim");if(s.consume_front("~FPGATop|"))return b.getStringAttr("~VitisShim|"+s.str());return attr;}
    if(auto a=dyn_cast<ArrayAttr>(attr)){SmallVector<Attribute> xs;for(auto x:a)xs.push_back(retarget(x));return b.getArrayAttr(xs);}
    if(auto d=dyn_cast<DictionaryAttr>(attr)){NamedAttrList xs;for(auto x:d)xs.set(x.getName(),isRetainedAnnotationLiteral(x.getName().getValue())?x.getValue():retarget(x.getValue()));return xs.getDictionary(ctx);}return attr;
  };
  auto updated=cast<ArrayAttr>(retarget(raw));SmallVector<Attribute> annotations(updated.begin(),updated.end());
  auto output=[&](StringRef suffix,StringRef body){annotations.push_back(b.getDictionaryAttr({b.getNamedAttr("class",b.getStringAttr(AnnotationClasses::OutputFile)),b.getNamedAttr("fileSuffix",b.getStringAttr(suffix)),b.getNamedAttr("body",b.getStringAttr(body))}));};
  output(".firesim_clocking.ipgen.tcl",clockTCL);output(".ctrl_cdc.ipgen.tcl",converterTCL("ctrl_cdc",true,ctrl.addr,ctrl.data,ctrl.id));
  if(hasMemory)output(".host_mem_cdc.ipgen.tcl",converterTCL("host_mem_cdc",false,64,64,memory.idBits));
  output(".defines.vh","// Vitis Shim requires no dynamically generated macros \n");output(".env.tcl","# Currenty unused");
  annotations.push_back(b.getDictionaryAttr({b.getNamedAttr("class",b.getStringAttr(AnnotationClasses::XDCPaths))}));
  c->setAttr("rawAnnotations",b.getArrayAttr(annotations));c.setName("VitisShim");return success();
}
