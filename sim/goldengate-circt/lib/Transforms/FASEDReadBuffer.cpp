// See LICENSE for license details.
// Oracle: Lib.scala MultiQueue and EgressUnit.scala ReadEgress, including its
// physical-ID allocator and per-virtual-ID linked lists when translation applies.
// Store data+last only. A synchronous read prefetches after an accepted
// dequeue and remembers the previous ID.
// Host R requires physical credit with translation and is always accepted
// without translation; the internal MultiQueue has its own full state.
// Qualified egress reset clears pointer/full/valid state, never RAM or read ID.
// Consumes flat R handshakes; exposes R payload and raw read-buffer dequeue.
// Request scheduling, target response/token wiring remain subsequent passes.
// All supported-profile, hierarchy and port checks precede mutation.
#include "goldengate/FASEDReadBuffer.h"
#include "mlir/IR/Builders.h"
#include "goldengate/FASEDModelStage.h"
#include "goldengate/FASEDGeometry.h"
#include "goldengate/FASEDReadTranslation.h"
#include "llvm/Support/MathExtras.h"
#include <functional>
using namespace mlir;
using namespace circt::firrtl;

namespace {
// EgressUnit.scala FreeList, ReorderBuffer and the host-burst allocation
// register. Lookup removes a RAT head; retirement separately frees its PID.
FModuleOp createReadTranslation(CircuitOp circuit, unsigned capacity, unsigned idBits, StringRef helperName) {
  auto *ctx=circuit.getContext();OpBuilder b(ctx);auto loc=circuit.getLoc();
  auto uint=[&](unsigned w){return UIntType::get(ctx,w);};auto bit=uint(1);
  unsigned bits=llvm::Log2_64_Ceil(capacity);
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  SmallVector<PortInfo> ports{
      {b.getStringAttr("clock"),ClockType::get(ctx),Direction::In},
      {b.getStringAttr("reset"),bit,Direction::In},
      {b.getStringAttr("hostId"),uint(idBits),Direction::In},
      {b.getStringAttr("hostValid"),bit,Direction::In},
      {b.getStringAttr("hostLast"),bit,Direction::In},
      {b.getStringAttr("hostReady"),bit,Direction::Out},
      {b.getStringAttr("enqueueId"),uint(bits),Direction::Out},
      {b.getStringAttr("lookup"),goldengate::getFASEDReadTranslationType(ctx,capacity,idBits),Direction::In}};
  auto module=b.create<FModuleOp>(loc,b.getStringAttr(helperName),
      ConventionAttr::get(ctx,Convention::Internal),ports);
  b.setInsertionPointToStart(module.getBodyBlock());
  auto arg=[&](unsigned i){return module.getBodyBlock()->getArgument(i);};
  auto field=[&](Value v,StringRef n)->Value{return b.create<SubfieldOp>(loc,v,n);};
  auto con=[&](Value d,Value s){b.create<StrictConnectOp>(loc,d,s);};
  auto c=[&](unsigned w,uint64_t v)->Value{return b.create<ConstantOp>(loc,uint(w),APInt(w,v));};
  auto reg=[&](unsigned w,StringRef n,bool reset,uint64_t init=0)->Value{
    if(reset)return b.create<RegResetOp>(loc,uint(w),arg(0),arg(1),c(w,init),n).getResult();
    return b.create<RegOp>(loc,uint(w),arg(0),n).getResult();
  };
  auto both=[&](Value x,Value y)->Value{return b.create<AndPrimOp>(loc,x,y);};
  auto either=[&](Value x,Value y)->Value{return b.create<OrPrimOp>(loc,x,y);};
  auto neg=[&](Value x)->Value{return b.create<NotPrimOp>(loc,x);};
  auto eq=[&](Value x,Value y)->Value{return b.create<EQPrimOp>(loc,x,y);};
  auto mux=[&](Value p,Value x,Value y)->Value{return b.create<MuxPrimOp>(loc,p,x,y);};
  auto any=[&](ArrayRef<Value> xs){Value v=c(1,0);for(auto x:xs)v=either(v,x);return v;};
  auto oneIndex=[&](ArrayRef<Value> xs){
    Value v=c(bits,0);
    for(auto [i,x]:llvm::enumerate(xs))v=b.create<OrPrimOp>(loc,v,mux(x,c(bits,i),c(bits,0)));
    return v;
  };
  auto select=[&](ArrayRef<Value> xs,Value index){
    Value v=xs.front();for(unsigned i=1;i<xs.size();++i)v=mux(eq(index,c(bits,i)),xs[i],v);return v;
  };
  Value nextValid=reg(1,"nextId_valid",true,1),nextId=reg(bits,"nextId_bits",true);
  Value burstValid=reg(1,"enqPIdReg_valid",true),burstId=reg(bits,"enqPIdReg_bits",false);
  SmallVector<Value> available,currentValid,currentId,nextLinkValid,nextLink,head;
  for(unsigned i=0;i<capacity;++i) {
    auto suffix=std::to_string(i);
    available.push_back(reg(1,"ids_"+suffix,true,i!=0));
    currentValid.push_back(reg(1,"rat_"+suffix+"_current_valid",true));
    currentId.push_back(reg(idBits,"rat_"+suffix+"_current_bits",false));
    nextLinkValid.push_back(reg(1,"rat_"+suffix+"_next_valid",true));
    nextLink.push_back(reg(bits,"rat_"+suffix+"_next_bits",false));
    head.push_back(reg(1,"rat_"+suffix+"_head",true));
  }
  Value lookup=arg(7),virtualId=field(lookup,"vId");
  SmallVector<Value> tails,heads;
  for(unsigned i=0;i<capacity;++i) {
    tails.push_back(both(both(eq(currentId[i],arg(2)),currentValid[i]),neg(nextLinkValid[i])));
    heads.push_back(both(eq(currentId[i],virtualId),head[i]));
  }
  Value tailExists=any(tails),parent=oneIndex(tails),physical=oneIndex(heads),ready=any(heads);
  con(field(lookup,"pId"),physical);con(field(lookup,"ready"),ready);
  Value translated=both(field(lookup,"valid"),ready);
  Value allocate=both(both(neg(burstValid),arg(3)),nextValid);
  Value parentPush=both(allocate,tailExists);
  Value parentPopped=both(translated,eq(physical,parent));
  Value newHead=either(neg(parentPush),parentPopped);
  Value promotedValid=both(translated,select(nextLinkValid,physical));
  Value promotedId=select(nextLink,physical);
  Value assertionEnable=neg(arg(1));
  for(unsigned i=0;i<capacity;++i) {
    Value index=c(bits,i),allocHere=both(allocate,eq(nextId,index));
    Value popHere=both(translated,eq(physical,index));
    Value appendHere=both(parentPush,eq(parent,index));
    Value promoteHere=both(promotedValid,eq(promotedId,index));
    con(currentValid[i],mux(popHere,c(1,0),mux(allocHere,c(1,1),currentValid[i])));
    con(currentId[i],mux(allocHere,arg(2),currentId[i]));
    con(nextLinkValid[i],mux(popHere,c(1,0),mux(appendHere,c(1,1),nextLinkValid[i])));
    con(nextLink[i],mux(appendHere,nextId,nextLink[i]));
    con(head[i],mux(popHere,c(1,0),mux(both(allocHere,newHead),c(1,1),
        mux(promoteHere,c(1,1),head[i]))));
    b.create<AssertOp>(loc,arg(0),head[i],both(assertionEnable,popHere),
        "ReadEgress can only translate a RAT head",ValueRange{},"");
  }
  // FreeList caches the next PID. A free overrides clearing the selected bit;
  // newly freed IDs do not bypass the registered lookahead in this cycle.
  Value nextAvailable=c(bits,capacity-1);
  for(unsigned i=capacity;i>0;--i)nextAvailable=mux(available[i-1],c(bits,i-1),nextAvailable);
  Value refresh=either(allocate,neg(nextValid));
  con(nextValid,mux(refresh,any(available),nextValid));
  con(nextId,mux(refresh,nextAvailable,nextId));
  for(unsigned i=0;i<capacity;++i) {
    Value returned=both(field(lookup,"freeValid"),eq(field(lookup,"freeId"),c(bits,i)));
    Value reserved=both(refresh,eq(nextAvailable,c(bits,i)));
    con(available[i],mux(returned,c(1,1),mux(reserved,c(1,0),available[i])));
  }
  Value hostReady=either(burstValid,nextValid),accepted=both(arg(3),hostReady);
  con(arg(5),hostReady);con(arg(6),mux(burstValid,burstId,nextId));
  con(burstValid,mux(accepted,mux(arg(4),c(1,0),c(1,1)),burstValid));
  con(burstId,mux(both(both(accepted,neg(arg(4))),neg(burstValid)),nextId,burstId));
  b.create<AssertOp>(loc,arg(0),either(hostReady,neg(arg(3))),assertionEnable,
      "ReadEgress host response requires an allocated physical ID",ValueRange{},"");
  return module;
}
} // namespace

static LogicalResult addFASEDReadBufferOne(CircuitOp circuit,unsigned modelIndex,unsigned modelCount,
    bool selected,bool validateOnly,std::string &error) {
  using namespace goldengate;
  FASEDModelStage stage(modelIndex,modelCount,selected,validateOnly,"FASEDIngressIssueWrapper","FASEDReadBufferWrapper");
  llvm::StringRef wrapperName=stage.wrapper;
  auto modelName=[&](llvm::StringRef base){return stage.name(base);};

  auto geometry = stage.geometry(circuit);
  auto reject = [&](llvm::StringRef s) { error = s.str(); return failure(); };
  if (!stage.accepts(circuit))
    return reject("FASED read buffer requires the active ingress issue wrapper");
  FModuleOp inner, engine;
  for (auto m : circuit.getOps<FModuleLike>()) {
    if (m.getModuleName() == wrapperName)
      return reject("FASED read buffer helper or wrapper already exists");
    if (m.getModuleName() == circuit.getName()) inner = dyn_cast<FModuleOp>(m.getOperation());
    if (m.getModuleName() == modelName("GGFASEDTokenEngine")) engine = dyn_cast<FModuleOp>(m.getOperation());
  }
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!inner || !engine || !raw) return reject("FASED read buffer needs top, engine and annotations");
  auto key = engine->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor");
  auto edge = goldengate::getFASEDEffectiveEdge(circuit, key);
  auto widths = key ? key.getAs<DictionaryAttr>("axi4Widths") : DictionaryAttr();
  auto has = [&](DictionaryAttr d, llvm::StringRef n, int v) {
    auto a = d ? d.getAs<IntegerAttr>(n) : IntegerAttr(); return a && !isa<BoolAttr>(a) && a.getValue().getBitWidth() <= 64 && a.getInt() == v;
  };
  auto reuse = edge ? edge.getAs<IntegerAttr>("idReuse") : IntegerAttr();
  auto flight = edge ? edge.getAs<IntegerAttr>("maxFlight") : IntegerAttr();
  if (!reuse || !flight || !edge.getAs<IntegerAttr>("maxReadTransfer") ||
      !validFASEDGeometry(geometry) || !has(widths, "addrBits", geometry.addrBits) ||
      !has(widths, "idBits", geometry.idBits))
    return reject("FASED requires a valid byte-addressable AXI data width, "
                  "transfer lengths, ID reuse and maxFlight");

  unsigned capacity=getFASEDEffectiveCapacity(circuit,geometry);
  if(!capacity)return reject("FASED read buffer needs positive request capacity");
  if(uint64_t(geometry.idReuse)*(uint64_t(1)<<geometry.idBits)*geometry.readBeats*geometry.dataBits>uint64_t(std::numeric_limits<int32_t>::max()) ||
      uint64_t(capacity)*geometry.readBeats*geometry.dataBits>uint64_t(std::numeric_limits<int32_t>::max()))
    return reject("FASED read storage exceeds the source Int geometry");
  bool translated=needsFASEDReadTranslation(geometry,capacity);
  // BaseConfig.maxReadsPerID uses edge.idReuse directly. ReadEgress chooses
  // physical queues only when its constructor's storage threshold is exceeded.
  unsigned entries = translated ? llvm::PowerOf2Ceil(geometry.readBeats) : geometry.readDepth();
  unsigned queues = translated ? capacity : (1u << geometry.idBits);
  unsigned addressWidth = translated ? llvm::Log2_64_Ceil(capacity) : geometry.idBits;
  unsigned pointerWidth = std::max(1u, llvm::Log2_64(entries));
  uint64_t memoryDepth = uint64_t(queues) * entries;
  std::string queueName = modelName("GGFASEDReadBuffer" + std::to_string(queues) + "x" + std::to_string(entries));
  for (auto m : circuit.getOps<FModuleLike>())
    if (m.getModuleName() == queueName ||
        (translated && m.getModuleName()==modelName("GGFASEDReadIDTranslation")))
      return reject("FASED read buffer helper or wrapper already exists");
  auto *ctx = circuit.getContext(); OpBuilder b(ctx); auto loc = circuit.getLoc();
  auto uint = [&](unsigned w) { return UIntType::get(ctx,w,false); }; auto bit = uint(1);
  auto bundle = [&](std::initializer_list<std::pair<llvm::StringRef,unsigned>> es) {
    SmallVector<BundleType::BundleElement> fields;
    for (auto [n,w] : es) fields.push_back({b.getStringAttr(n),false,uint(w)});
    return BundleType::get(ctx,fields);
  };
  auto token = [&](FIRRTLBaseType t) { return BundleType::get(ctx,{
      {b.getStringAttr("ready"),true,bit},{b.getStringAttr("valid"),false,bit},
      {b.getStringAttr("bits"),false,t}}); };
  auto responses = bundle({{"rReady",1},{"rValid",1},{"rLast",1},{"bReady",1},{"bValid",1}});
  auto stored = bundle({{"data", geometry.dataBits}, {"last", 1}});
  auto read = bundle({{"user", 1},
                      {"id", geometry.idBits},
                      {"last", 1},
                      {"data", geometry.dataBits},
                      {"resp", 2}});
  auto port = [&](llvm::StringRef n, Type t, Direction d) -> std::optional<unsigned> {
    for (auto [i,p] : llvm::enumerate(inner.getPorts()))
      if (p.name == n && p.type == t && p.direction == d) return i;
    return std::nullopt;
  };
  auto clock = port("hostClock",ClockType::get(ctx),Direction::In);
  auto reset = port(modelName("fased_egress_reset"),bit,Direction::Out);
  auto host = port(modelName("fased_host_responses"),responses,Direction::In);
  if (!clock || !reset || !host) return reject("FASED read buffer needs exact clock, egress reset and host response boundary");
  for (auto p : inner.getPorts())
    if (p.name == modelName("fased_host_read_response") || p.name == modelName("fased_host_write_responses") ||
        p.name == modelName("fased_read_buffer_address") || p.name == modelName("fased_read_buffer_deq"))
      return reject("FASED read buffer boundary already exists");
  if(translated)for(auto p:inner.getPorts())if(p.name==modelName("fased_read_translation"))
    return reject("FASED read translation boundary already exists");
  bool used = false; circuit.walk([&](InstanceOp i) { used |= i.getModuleName() == inner.getName(); });
  if (used) return reject("FASED read buffer needs an uninstantiated top");

  FModuleOp translation;
  if(validateOnly)return success();
  if(translated)translation=createReadTranslation(circuit,capacity,geometry.idBits,modelName("GGFASEDReadIDTranslation"));
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  SmallVector<PortInfo> hp{{b.getStringAttr("clock"),ClockType::get(ctx),Direction::In},
      {b.getStringAttr("reset"),bit,Direction::In},{b.getStringAttr("enq"),token(stored),Direction::In},
      {b.getStringAttr("deq"),token(stored),Direction::Out},
      {b.getStringAttr("enqAddr"),uint(addressWidth),Direction::In},{b.getStringAttr("deqAddr"),uint(addressWidth),Direction::In},
      {b.getStringAttr("empty"),bit,Direction::Out}};
  auto queue = b.create<FModuleOp>(loc,b.getStringAttr(queueName),ConventionAttr::get(ctx,Convention::Internal),hp);
  b.setInsertionPointToStart(queue.getBodyBlock());
  auto arg = [&](unsigned i) { return queue.getBodyBlock()->getArgument(i); };
  auto field = [&](Value v,llvm::StringRef n)->Value { return b.create<SubfieldOp>(loc,v,n); };
  auto connect = [&](Value d,Value s) { b.create<StrictConnectOp>(loc,d,s); };
  auto constant = [&](unsigned w,uint64_t v)->Value { return b.create<ConstantOp>(loc,uint(w),APInt(w,v)); };
  auto reg = [&](unsigned w,llvm::StringRef n)->Value {
    return b.create<RegResetOp>(loc,uint(w),arg(0),arg(1),constant(w,0),n).getResult();
  };
  auto both = [&](Value a,Value z)->Value { return b.create<AndPrimOp>(loc,a,z); };
  auto either = [&](Value a,Value z)->Value { return b.create<OrPrimOp>(loc,a,z); };
  auto neg = [&](Value a)->Value { return b.create<NotPrimOp>(loc,a); };
  auto eq = [&](Value a,Value z)->Value { return b.create<EQPrimOp>(loc,a,z); };
  auto mux = [&](Value c,Value a,Value z)->Value { return b.create<MuxPrimOp>(loc,c,a,z); };
  auto inc = [&](Value v) -> Value {
    return entries == 1
               ? constant(pointerWidth, 0)
               : Value(b.create<BitsPrimOp>(
                     loc,
                     b.create<AddPrimOp>(loc, v, constant(pointerWidth, 1)),
                     pointerWidth - 1,
                     0));
  };
  SmallVector<Value> enqPtrs,deqPtrs,fullFlags;
  for (unsigned i=0;i<queues;++i) {
    enqPtrs.push_back(reg(pointerWidth,"enqPtrs_"+std::to_string(i)));
    deqPtrs.push_back(reg(pointerWidth,"deqPtrs_"+std::to_string(i)));
    fullFlags.push_back(reg(1,"maybe_full_"+std::to_string(i)));
  }
  Value previousId = b.create<RegOp>(loc,uint(addressWidth),arg(0),"deqAddrReg").getResult();
  Value deqValid = reg(1,"deqValid"); connect(previousId,arg(5));
  auto select = [&](ArrayRef<Value> values,Value id)->Value {
    Value v=values.front(); for (unsigned i=1;i<queues;++i) v=mux(eq(id,constant(addressWidth,i)),values[i],v); return v;
  };
  Value wp=select(enqPtrs,arg(4)),rp=select(deqPtrs,arg(5)),ep=select(enqPtrs,arg(5));
  Value full=both(eq(wp,select(deqPtrs,arg(4))),select(fullFlags,arg(4)));
  Value ready=neg(full),push=both(ready,field(arg(2),"valid"));
  Value pop=both(deqValid,field(arg(3),"ready")),sameId=eq(arg(4),previousId);
  Value advance=both(pop,eq(previousId,arg(5))),nextRP=inc(rp);
  Value empty=mux(advance,eq(nextRP,ep),both(eq(rp,ep),neg(select(fullFlags,arg(5)))));
  connect(field(arg(2),"ready"),ready);connect(field(arg(3),"valid"),deqValid);
  connect(arg(6),empty);connect(deqValid,neg(empty));
  for (unsigned i=0;i<queues;++i) {
    Value enqId=eq(arg(4),constant(addressWidth,i)),deqId=eq(previousId,constant(addressWidth,i));
    connect(enqPtrs[i],mux(both(push,enqId),inc(enqPtrs[i]),enqPtrs[i]));
    connect(deqPtrs[i],mux(both(pop,deqId),inc(deqPtrs[i]),deqPtrs[i]));
    Value different=mux(both(pop,deqId),constant(1,0),mux(both(push,enqId),constant(1,1),fullFlags[i]));
    connect(fullFlags[i],mux(sameId,mux(both(enqId,b.create<XorPrimOp>(loc,push,pop)),push,fullFlags[i]),different));
  }
  SmallVector<Type> memTypes{
      MemOp::getTypeForPort(
          memoryDepth, uint(geometry.dataBits + 1), MemOp::PortKind::Read),
      MemOp::getTypeForPort(
          memoryDepth, uint(geometry.dataBits + 1), MemOp::PortKind::Write)};
  SmallVector<Attribute> memNames{b.getStringAttr("read"),b.getStringAttr("write")};
  auto ram=b.create<MemOp>(loc,memTypes,1,1,memoryDepth,RUWAttr::Undefined,memNames,"ram");
  // Private origin mark: the RTL emitter validates the live packing and records
  // the actual lowered storage/capture identities, then removes this on its clone.
  if(translated || memoryDepth<16)
    ram->setAttr("goldengate.fasedReadBufferMemory",b.getDictionaryAttr({
        b.getNamedAttr("physicalQueues",b.getI64IntegerAttr(queues)),
        b.getNamedAttr("entries",b.getI64IntegerAttr(entries))}));
  else ram->setAttr("goldengate.fasedReadBufferMemory", b.getUnitAttr());
  auto reader=ram.getResult(0),writer=ram.getResult(1);
  connect(field(reader,"clk"),arg(0));connect(field(reader,"en"),constant(1,1));
  connect(field(reader, "addr"),
          entries == 1 ? arg(5)
                       : Value(b.create<CatPrimOp>(
                             loc, arg(5), mux(advance, nextRP, rp))));
  Value readData=field(reader,"data"),out=field(arg(3),"bits"),in=field(arg(2),"bits");
  connect(field(out, "data"),
          b.create<BitsPrimOp>(loc, readData, geometry.dataBits, 1));
  connect(field(out,"last"),b.create<BitsPrimOp>(loc,readData,0,0));
  connect(field(writer,"clk"),arg(0));connect(field(writer,"en"),push);
  connect(field(writer, "mask"), constant(1, 1));
  connect(field(writer, "addr"),
          entries == 1 ? arg(4) : Value(b.create<CatPrimOp>(loc, arg(4), wp)));
  connect(field(writer,"data"),b.create<CatPrimOp>(loc,field(in,"data"),field(in,"last")));

  SmallVector<PortInfo> ports;SmallVector<unsigned> copied;
  for (auto [i,p] : llvm::enumerate(inner.getPorts())) if (i!=*host) { copied.push_back(i);ports.push_back(p); }
  unsigned added=ports.size();
  ports.push_back({b.getStringAttr(modelName("fased_host_write_responses")),bundle({{"bReady",1},{"bValid",1}}),Direction::In});
  ports.push_back({b.getStringAttr(modelName("fased_host_read_response")),token(read),Direction::In});
  ports.push_back({b.getStringAttr(modelName("fased_read_buffer_address")),uint(addressWidth),Direction::In});
  ports.push_back({b.getStringAttr(modelName("fased_read_buffer_deq")),token(stored),Direction::Out});
  if(translated)ports.push_back({b.getStringAttr(modelName("fased_read_translation")),
      getFASEDReadTranslationType(ctx,capacity,geometry.idBits),Direction::In});
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  auto wrapper=b.create<FModuleOp>(loc,b.getStringAttr(wrapperName),inner.getConventionAttr(),ports);
  b.setInsertionPointToStart(wrapper.getBodyBlock());
  auto sim=b.create<InstanceOp>(loc,inner,"sim"),buffer=b.create<InstanceOp>(loc,queue,"readBuffer");
  auto outer=[&](unsigned i) { return wrapper.getBodyBlock()->getArgument(llvm::find(copied,i)-copied.begin()); };
  auto extra=[&](unsigned i) { return wrapper.getBodyBlock()->getArgument(added+i); };
  for (auto [j,i] : llvm::enumerate(copied)) {
    Value v=wrapper.getBodyBlock()->getArgument(j);auto p = inner.getPortDirection(i);
    b.create<ConnectOp>(loc,p==Direction::In?sim.getResult(i):v,p==Direction::In?v:sim.getResult(i));
  }
  connect(buffer.getResult(0),outer(*clock));connect(buffer.getResult(1),sim.getResult(*reset));
  Value hostRead=extra(1),bits=field(hostRead,"bits"),queueEnq=buffer.getResult(2),flat=sim.getResult(*host);
  // ReadEgress does not backpressure host R in the non-translation branch.
  Value physicalAllocation;
  if(translated) {
    auto ids=b.create<InstanceOp>(loc,translation,"readIdTranslation");
    connect(ids.getResult(0),outer(*clock));connect(ids.getResult(1),sim.getResult(*reset));
    connect(ids.getResult(2),field(bits,"id"));connect(ids.getResult(3),field(hostRead,"valid"));
    connect(ids.getResult(4),field(bits,"last"));
    connect(field(hostRead,"ready"),ids.getResult(5));
    physicalAllocation=ids.getResult(6);
    b.create<ConnectOp>(loc,ids.getResult(7),extra(4));
  } else {
    connect(field(hostRead,"ready"),constant(1,1));
  }
  connect(field(flat,"rReady"),field(hostRead,"ready"));
  connect(field(flat,"rValid"),field(hostRead,"valid"));connect(field(flat,"rLast"),field(bits,"last"));
  for (auto n : {"bReady","bValid"}) connect(field(flat,n),field(extra(0),n));
  connect(field(queueEnq,"valid"),field(hostRead,"valid"));
  for (auto n : {"data","last"}) connect(field(field(queueEnq,"bits"),n),field(bits,n));
  connect(buffer.getResult(4),translated?physicalAllocation:field(bits,"id"));
  connect(buffer.getResult(5),extra(2));
  b.create<ConnectOp>(loc,extra(3),buffer.getResult(3));

  std::string oldPrefix="~"+circuit.getName().str(),newPrefix="~"+wrapperName.str();
  std::string modulePrefix="|"+inner.getName().str()+">";
  std::function<Attribute(Attribute)> retarget=[&](Attribute attr)->Attribute {
    if (auto s=dyn_cast<StringAttr>(attr)) {
      auto v=s.getValue();if (v==oldPrefix) return b.getStringAttr(newPrefix);
      if (!v.consume_front(oldPrefix+"|")) return attr;
      std::string suffix="|"+v.str();llvm::StringRef ref(suffix);
      if (ref.consume_front(modulePrefix)) {
        auto n=ref.take_front(ref.find_first_of(".["));
        for (auto i:copied) if (n==inner.getPortName(i)) { suffix="|"+wrapperName.str()+">"+ref.str();break; }
        llvm::StringRef leaf=ref;
        if (leaf.consume_front(modelName("fased_host_responses."))) {
          if (leaf=="bReady"||leaf=="bValid") suffix="|"+wrapperName.str()+(">"+modelName("fased_host_write_responses."))+leaf.str();
          for (auto [oldName,newName]: {std::pair<llvm::StringRef,llvm::StringRef>{"rReady","ready"},{"rValid","valid"},{"rLast","bits.last"}})
            if (leaf==oldName) suffix="|"+wrapperName.str()+(">"+modelName("fased_host_read_response."))+newName.str();
        }
      }
      return b.getStringAttr(newPrefix+suffix);
    }
    if (auto a=dyn_cast<ArrayAttr>(attr)) { SmallVector<Attribute> values;for (auto v:a) values.push_back(retarget(v));return b.getArrayAttr(values); }
    if (auto d=dyn_cast<DictionaryAttr>(attr)) { NamedAttrList values;for (auto v:d) values.set(v.getName(),retarget(v.getValue()));return values.getDictionary(ctx); }
    return attr;
  };
  SmallVector<Attribute> annotations;for (auto a:raw) annotations.push_back(retarget(a));
  circuit->setAttr("rawAnnotations",b.getArrayAttr(annotations));circuit.setName(wrapperName);
  return success();
}

LogicalResult goldengate::addFASEDReadBuffer(CircuitOp circuit,std::string &error) {
  return runFASEDModelStage(circuit,error,addFASEDReadBufferOne);
}
