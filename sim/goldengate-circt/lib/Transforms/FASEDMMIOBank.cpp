// See LICENSE for license details.
// Oracle: FASEDMemoryTimingModel.attachIO/attach and Widget.genCRFile.
// Requires: uninstantiated histogram wrapper and the six exact recorded MCR
// fragment types/maps. All checks precede mutation; no state is duplicated.
// Mutations: join Decoupled reads/writes and fan out wstrb in a new wrapper.
// Output: 21 ordered 32-bit MCR words, with ready flowing opposite valid/bits.
// Annotations: copied ports transfer; indexed fragment lanes transfer to their
// global lane. Whole-fragment references stay on the retained inner module.
// Annotations consumed/produced: none; retained constructor is inspected.
// Analyses required: fragment port/map identity. No cached analysis is used;
// existing model/channel/clock identities and module bodies are preserved.
// Scope: default LatencyPipe/register and occupancy-histogram profile;
// maxFlight sizes the request machinery, not this register catalog.
#include "goldengate/FASEDMMIOBank.h"
#include "goldengate/ControlAddressDecode.h"
#include "mlir/IR/Builders.h"
#include "goldengate/FASEDBankStage.h"
#include "goldengate/FASEDControlBanks.h"
#include <functional>
using namespace mlir;
using namespace circt::firrtl;

static LogicalResult addFASEDMMIOBankOne(CircuitOp circuit,unsigned index,unsigned count,bool selected,bool validateOnly,std::string &error) {
  using namespace goldengate;
  FASEDModelStage stage(index,count,selected,validateOnly,"FASEDHistogramsWrapper","FASEDMMIOWrapper");
  auto modelName=[&](llvm::StringRef name){return stage.name(name);};
  llvm::StringRef wrapperName=stage.wrapper;
  const std::string controlName=modelName("fasedBridge_mcr");
  auto reject=[&](llvm::StringRef why){error=why.str();return failure();};
  if(!stage.accepts(circuit))
    return reject("FASED MMIO bank requires the active histogram wrapper");
  const std::string moduleNames[]{modelName("GGFASEDLatencyRegisters"),modelName("GGFASEDRequestLimits"),
      modelName("GGFASEDHistograms"),modelName("GGFASEDStatistics"),modelName("GGFASEDFunctionalModelRegister"),modelName("GGFASEDResponseErrors")};
  const std::string fragments[]{modelName("fased_latency_mcr"),modelName("fased_request_limits_mcr"),
      modelName("fased_histograms_mcr"),modelName("fased_statistics_mcr"),modelName("fased_functional_model_mcr"),modelName("fased_response_errors_mcr")};
  const llvm::StringRef names[]{"writeLatency","readLatency","writeMaxReqs","readMaxReqs",
      "writeOutstandingHistogram_0","writeOutstandingHistogram_1","writeOutstandingHistogram_2",
      "writeOutstandingHistogram_3","writeOutstandingHistogram_4","readOutstandingHistogram_0",
      "readOutstandingHistogram_1","readOutstandingHistogram_2","readOutstandingHistogram_3",
      "readOutstandingHistogram_4","totalWriteBeats","totalReadBeats","totalWrites","totalReads",
      "relaxFunctionalModel","rrespError","brespError"};
  FModuleOp inner,engine; FModuleOp banks[6];
  for(auto m:circuit.getOps<FModuleLike>()) {
    if(m.getName()==wrapperName)return reject("FASED MMIO wrapper already exists");
    if(m.getName()==circuit.getName())inner=dyn_cast<FModuleOp>(m.getOperation());
    if(m.getName()==modelName("GGFASEDTokenEngine"))engine=dyn_cast<FModuleOp>(m.getOperation());
    for(unsigned j=0;j<6;++j)if(m.getName()==moduleNames[j])banks[j]=dyn_cast<FModuleOp>(m.getOperation());
  }
  auto raw=circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if(!inner || !raw)return reject("FASED MMIO bank needs a top and retained annotations");
  auto key=engine?engine->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor"):DictionaryAttr();
  auto edge=goldengate::getFASEDEffectiveEdge(circuit, key);
  auto flight=edge?edge.getAs<IntegerAttr>("maxFlight"):IntegerAttr();
  if(!flight || isa<BoolAttr>(flight) || flight.getValue().getBitWidth()>64 || flight.getInt()<=0)
    return reject("FASED MMIO bank requires a positive 64-bit maxFlight constructor");
  SmallVector<llvm::StringRef> modules;for(auto &name:moduleNames)modules.push_back(name);
  for(auto bank:banks)if(!bank || failed(validateFASEDControlBankIdentity(circuit,bank.getName(),index,count,error)))return reject("FASED aggregate bank identity differs");
  ControlMMIOWidget registry;
  if(failed(deriveControlMMIORegistry(circuit,"FASEDMemoryTimingModel_"+std::to_string(index),modules,registry,error)))
    return failure();
  if(registry.registerCount!=std::size(names))
    return reject("FASED fragment registry differs from the recorded 21-word profile");
  auto *ctx=circuit.getContext();OpBuilder b(ctx);auto loc=circuit.getLoc();
  auto uint=[&](unsigned w){return UIntType::get(ctx,w,false);};auto bit=uint(1);
  auto token=BundleType::get(ctx,{{b.getStringAttr("ready"),true,bit},
      {b.getStringAttr("valid"),false,bit},{b.getStringAttr("bits"),false,uint(32)}});
  auto mcrType=[&](unsigned size){auto words=FVectorType::get(token,size);
    return BundleType::get(ctx,{{b.getStringAttr("read"),false,words},
      {b.getStringAttr("write"),true,words},{b.getStringAttr("wstrb"),true,uint(4)}});};
  unsigned indices[6];SmallVector<Attribute> registers(registry.registerCount);
  // Row order identifies each fragment's local lane. Its byte offset identifies
  // the aggregate lane, independently of fragment or metadata ordering.
  SmallVector<unsigned> words[6];
  for(unsigned j=0;j<6;++j) {
    auto rows=banks[j]->getAttrOfType<ArrayAttr>("goldengate.mmioRegisters");
    auto type=mcrType(rows.size());
    bool typedBank=false;
    for(auto p:banks[j].getPorts())
      typedBank|=p.name=="mcr" && p.direction==Direction::Out && p.type==type;
    if(!typedBank)return reject("FASED fragment registry does not match its typed MCR bank");
    std::optional<unsigned> index;
    for(auto [i,p]:llvm::enumerate(inner.getPorts())) {
      if(p.name==controlName)return reject("FASED aggregate MCR port already exists");
      if(p.name==fragments[j] && p.direction==Direction::Out && p.type==type)index=i;
    }
    if(!index || !banks[j])return reject("FASED MMIO bank needs six exact register fragments");
    indices[j]=*index;
    for(auto attr:rows) {
      auto row=cast<DictionaryAttr>(attr);
      auto name=row?row.getAs<StringAttr>("name"):StringAttr();
      auto offset=row?row.getAs<IntegerAttr>("offset"):IntegerAttr();
      unsigned word=offset.getValue().getZExtValue()/4;
      auto read=row?row.getAs<BoolAttr>("readable"):BoolAttr();
      auto write=row?row.getAs<BoolAttr>("writeable"):BoolAttr();
      if(!name || name.getValue()!=names[word] || !offset || offset.getInt()!=4*word ||
          !read || !read.getValue() || !write || write.getValue()!=(word<4 || word==18))
        return reject("FASED fragment MMIO map differs from the recorded 21-word layout");
      words[j].push_back(word);
      registers[word]=row;
    }
  }
  bool used=false;circuit.walk([&](InstanceOp i){used|=i.getModuleName()==inner.getName();});
  if(used)return reject("FASED MMIO bank needs an uninstantiated top");

  SmallVector<PortInfo> ports;SmallVector<unsigned> copied;
  for(auto [i,p]:llvm::enumerate(inner.getPorts()))
    if(!llvm::is_contained(indices,i)){copied.push_back(i);ports.push_back(p);}
  ports.push_back({b.getStringAttr(controlName),mcrType(registry.registerCount),Direction::Out});
  if(validateOnly)return success();
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper=b.create<FModuleOp>(loc,b.getStringAttr(wrapperName),inner.getConventionAttr(),ports);
  wrapper->setAttr("goldengate.mmioRegisters",b.getArrayAttr(registers));
  b.setInsertionPointToStart(wrapper.getBodyBlock());auto sim=b.create<InstanceOp>(loc,inner,"sim");
  for(auto [j,i]:llvm::enumerate(copied)) {
    auto p = inner.getPortDirection(i);Value external=wrapper.getArgument(j);
    b.create<ConnectOp>(loc,p==Direction::In?sim.getResult(i):external,
        p==Direction::In?external:sim.getResult(i));
  }
  auto field=[&](Value v,llvm::StringRef name)->Value{return b.create<SubfieldOp>(loc,v,name);};
  auto lane=[&](Value v,llvm::StringRef group,unsigned i)->Value{
    return b.create<SubindexOp>(loc,field(v,group),i);};
  Value aggregate=wrapper.getArguments().back();
  for(unsigned j=0;j<6;++j) {
    Value fragment=sim.getResult(indices[j]);
    b.create<StrictConnectOp>(loc,field(fragment,"wstrb"),field(aggregate,"wstrb"));
    for(auto [k,word]:llvm::enumerate(words[j])) {
      b.create<ConnectOp>(loc,lane(aggregate,"read",word),lane(fragment,"read",k));
      b.create<ConnectOp>(loc,lane(fragment,"write",k),lane(aggregate,"write",word));
    }
  }
  std::string oldPrefix="~"+circuit.getName().str(),newPrefix="~"+wrapperName.str();
  std::string modulePrefix="|"+inner.getName().str()+">";
  std::function<Attribute(Attribute)> retarget=[&](Attribute a)->Attribute {
    if(auto s=dyn_cast<StringAttr>(a)) {
      auto v=s.getValue();if(v==oldPrefix)return b.getStringAttr(newPrefix);
      if(!v.consume_front(oldPrefix+"|"))return a;
      std::string suffix="|"+v.str();llvm::StringRef ref(suffix);
      if(ref.consume_front(modulePrefix)) {
        auto local=ref.take_front(ref.find_first_of(".["));
        for(auto i:copied)if(local==inner.getPortName(i))
          return b.getStringAttr(newPrefix+"|"+wrapperName.str()+">"+ref.str());
        for(unsigned j=0;j<6;++j)if(local==fragments[j]) {
          auto tail=ref.drop_front(local.size());
          if(tail==".wstrb")return b.getStringAttr(newPrefix+"|"+wrapperName.str()+">"+controlName+tail.str());
          for(auto group:{llvm::StringRef("read"),llvm::StringRef("write")}) {
            auto remaining=tail;if(!remaining.consume_front("."+group.str()+"["))continue;
            unsigned n;auto end=remaining.find(']');
            if(end==llvm::StringRef::npos || remaining.take_front(end).getAsInteger(10,n) || n>=words[j].size())continue;
            return b.getStringAttr(newPrefix+"|"+wrapperName.str()+">"+controlName+"."+group.str()+"["+
                std::to_string(words[j][n])+"]"+remaining.drop_front(end+1).str());
          }
        }
      }
      return b.getStringAttr(newPrefix+suffix);
    }
    if(auto arr=dyn_cast<ArrayAttr>(a)){SmallVector<Attribute> vs;for(auto v:arr)vs.push_back(retarget(v));return b.getArrayAttr(vs);}
    if(auto d=dyn_cast<DictionaryAttr>(a)){NamedAttrList vs;for(auto v:d)vs.set(v.getName(),retarget(v.getValue()));return vs.getDictionary(ctx);}
    return a;
  };
  circuit->setAttr("rawAnnotations",retarget(raw));circuit.setName(wrapperName);return success();
}

LogicalResult goldengate::addFASEDMMIOBank(CircuitOp circuit,std::string &error) {
 return runFASEDModelStage(circuit,error,addFASEDMMIOBankOne);
}
