// See LICENSE for license details.
// Oracle: IngressUnit.scala deadlock checks. Observe the actual enqueue valid
// and ready signals, never an accepted-enqueue pulse. Append a policy input
// through the unique ingress wrapper chain; existing ports and identities stay
// unchanged. Qualified ingress reset disables assertions on the host clock.
// All hierarchy, boundary and collision checks precede mutation.
#include "goldengate/FASEDIngressDeadlock.h"
#include "goldengate/FASEDRequestLimits.h"
#include "goldengate/FASEDModelStage.h"
#include <map>
#include <set>
#include <functional>
#include "mlir/IR/Builders.h"
#include <tuple>
using namespace mlir;
using namespace circt::firrtl;

static LogicalResult addFASEDIngressDeadlockLegacy(CircuitOp circuit,
                                               std::string &error) {
  auto reject = [&](llvm::StringRef message) { error = message.str(); return failure(); };
  constexpr llvm::StringLiteral helperName = "GGFASEDIngressDeadlock";
  constexpr llvm::StringLiteral contextName = "fased_ingress_deadlock_context";
  const bool selected = circuit.getName() == "GGSelectedPrintFASEDIngressIssueWrapper";
  if ((!selected && circuit.getName() != "GGFASEDIngressIssueWrapper") ||
      !circuit->getAttrOfType<ArrayAttr>("rawAnnotations"))
    return reject("FASED deadlock checks require the active issue wrapper and annotations");
  const llvm::StringRef legacy[]{"GGFASEDIngressIssueWrapper", "GGFASEDIngressOrderWrapper",
      "GGFASEDIngressCreditsWrapper", "GGFASEDIngressARQueueWrapper",
      "GGFASEDIngressWQueueWrapper", "GGFASEDIngressAWWrapper", "GGFASEDIngressAW"};
  const llvm::StringRef print[]{"GGSelectedPrintFASEDIngressIssueWrapper",
      "GGSelectedPrintFASEDIngressOrderWrapper", "GGSelectedPrintFASEDIngressCreditsWrapper",
      "GGSelectedPrintFASEDIngressARQueueWrapper", "GGSelectedPrintFASEDIngressWQueueWrapper",
      "GGSelectedPrintFASEDIngressAWWrapper", "GGFASEDIngressAW"};
  auto names = selected ? ArrayRef<llvm::StringRef>(print) : ArrayRef<llvm::StringRef>(legacy);
  SmallVector<FModuleOp> modules;
  for (auto name : names) {
    FModuleOp found;
    for (auto m : circuit.getOps<FModuleLike>()) {
      if (m.getModuleName() == helperName)
        return reject("FASED deadlock helper already exists");
      if (m.getModuleName() == name) found = dyn_cast<FModuleOp>(m.getOperation());
    }
    if (!found) return reject("FASED deadlock checks require the recorded ingress hierarchy");
    for (auto p : found.getPorts()) if (p.name == contextName)
      return reject("FASED deadlock policy input already exists");
    modules.push_back(found);
  }
  FModuleOp engine;
  for (auto m : circuit.getOps<FModuleOp>())
    if (m.getName() == "GGFASEDTokenEngine") engine = m;
  if (!engine) return reject("FASED ingress requires the mapped token engine");
  unsigned depth, countWidth;
  if (failed(goldengate::getFASEDRequestLimitProfile(circuit, depth, countWidth, error)))
    return failure();
  const std::string queueName = "GGFASEDIngressAWQueue" + std::to_string(depth);
  SmallVector<InstanceOp> chain;
  for (unsigned j = 0; j < modules.size(); ++j) {
    SmallVector<InstanceOp> uses;
    circuit.walk([&](InstanceOp i) { if (i.getModuleName() == names[j]) uses.push_back(i); });
    if (j == 0 ? !uses.empty() : uses.size() != 1)
      return reject("FASED deadlock checks require unique ingress instances and an uninstantiated top");
    if (j && (uses[0]->getParentOfType<FModuleOp>() != modules[j-1] ||
        uses[0].getInstanceName() != (j == 6 ? "ingressAW" : "sim")))
      return reject("FASED deadlock checks require the recorded sim/ingressAW chain");
    if (j) chain.push_back(uses[0]);
  }
  auto *ctx = circuit.getContext(); OpBuilder b(ctx); auto loc = circuit.getLoc();
  auto bit = UIntType::get(ctx, 1, false);
  auto context = BundleType::get(ctx, {{b.getStringAttr("relaxed"),false,bit},
      {b.getStringAttr("awEmpty"),false,bit},{b.getStringAttr("wEmpty"),false,bit},
      {b.getStringAttr("orderValid"),false,bit}});
  auto port = [&](FModuleOp m, llvm::StringRef name, Type type, Direction dir) -> std::optional<unsigned> {
    for (auto [i,p] : llvm::enumerate(m.getPorts()))
      if (p.name == name && p.type == type && p.direction == dir) return i;
    return std::nullopt;
  };
  auto relaxed = port(modules[0], "fased_ingress_relaxed", bit, Direction::In);
  auto creditsType = BundleType::get(ctx, {{b.getStringAttr("awValue"),false,UIntType::get(ctx,countWidth,false)},
      {b.getStringAttr("wValue"),false,UIntType::get(ctx,countWidth,false)},
      {b.getStringAttr("awEmpty"),false,bit},{b.getStringAttr("wEmpty"),false,bit},
      {b.getStringAttr("writeReqDone"),false,bit}});
  auto credits = port(modules[0], "fased_ingress_credits", creditsType, Direction::Out);
  auto orderType = BundleType::get(ctx, {{b.getStringAttr("ready"),true,bit},
      {b.getStringAttr("valid"),false,bit},{b.getStringAttr("bits"),false,bit}});
  auto order = port(modules[1], "fased_ingress_order", orderType, Direction::Out);
  auto gates = modules.back();
  auto clock = port(gates,"clock",ClockType::get(ctx),Direction::In);
  auto reset = port(gates,"reset",bit,Direction::In);
  std::optional<unsigned> w;
  for (auto [i,p] : llvm::enumerate(gates.getPorts())) if (p.name == "w_enq" && p.direction == Direction::Out) {
    auto t = dyn_cast<BundleType>(p.type);
    if (t && t.getElements().size() == 3 && t.getElements()[0].name == "ready" &&
        t.getElements()[0].isFlip && t.getElements()[0].type == bit &&
        t.getElements()[1].name == "valid" && !t.getElements()[1].isFlip &&
        t.getElements()[1].type == bit) w = i;
  }
  InstanceOp awQueue;
  for (auto i : gates.getOps<InstanceOp>()) {
    if (i.getInstanceName() == "ingressDeadlock")
      return reject("FASED deadlock assertion instance already exists");
    if (i.getInstanceName() == "awQueue" && i.getModuleName() == queueName) awQueue = i;
  }
  if (!relaxed || !credits || !order || !clock || !reset || !w || !awQueue ||
      awQueue.getNumResults() < 3 || awQueue.getPortNameStr(2) != "enq")
    return reject("FASED deadlock checks need exact policy, credits, order and enqueue boundaries");
  auto awType = dyn_cast<BundleType>(awQueue.getResult(2).getType());
  if (!awType || awType.getElements().size() != 3 || awType.getElements()[0].name != "ready" ||
      !awType.getElements()[0].isFlip || awType.getElements()[0].type != bit ||
      awType.getElements()[1].name != "valid" || awType.getElements()[1].isFlip ||
      awType.getElements()[1].type != bit)
    return reject("FASED deadlock checks need Decoupled AW enqueue");

  b.setInsertionPointToEnd(circuit.getBodyBlock());
  SmallVector<PortInfo> hp{{b.getStringAttr("clock"),ClockType::get(ctx),Direction::In}};
  for (auto n : {"reset","relaxed","awEmpty","wEmpty","orderValid",
                 "awValid","awReady","wValid","wReady"})
    hp.push_back({b.getStringAttr(n),bit,Direction::In});
  auto helper = b.create<FModuleOp>(loc,b.getStringAttr(helperName),
      ConventionAttr::get(ctx,Convention::Internal),hp);
  b.setInsertionPointToStart(helper.getBodyBlock());
  auto arg = [&](unsigned i) { return helper.getBodyBlock()->getArgument(i); };
  auto neg = [&](Value v)->Value { return b.create<NotPrimOp>(loc,v); };
  auto both = [&](Value a,Value z)->Value { return b.create<AndPrimOp>(loc,a,z); };
  Value enabled = neg(arg(1));
  for (auto [valid,ready,empty,message] : {
      std::tuple<unsigned,unsigned,unsigned,llvm::StringRef>{8,9,4,
        "DEADLOCK: Timing model requests w enqueue, but wQueue is full and cannot drain"},
      {6,7,3,"DEADLOCK: Timing model requests aw enqueue, but is awQueue is full and cannot drain"}}) {
    Value cannotDrain = b.create<MuxPrimOp>(loc,arg(2),arg(empty),neg(arg(5)));
    Value permitted = neg(both(both(arg(valid),neg(arg(ready))),cannotDrain));
    b.create<AssertOp>(loc,arg(0),permitted,enabled,message,ValueRange{},"");
  }
  auto field = [&](Value v,llvm::StringRef n)->Value { return b.create<SubfieldOp>(loc,v,n); };
  auto connect = [&](Value d,Value s) { b.create<StrictConnectOp>(loc,d,s); };
  // Append ports and clone uses from the bottom up. Existing values keep their
  // indices, annotations and all users, including the queue ready feedback.
  for (unsigned j = modules.size()-1; j > 0; --j) {
    unsigned index = modules[j].getNumPorts();
    SmallVector<std::pair<unsigned,PortInfo>> added{{index,
        PortInfo(b.getStringAttr(contextName),context,Direction::In)}};
    modules[j].insertPorts(added);
    InstanceOp replacement = chain[j-1].cloneAndInsertPorts(added);
    for (unsigned i = 0; i < chain[j-1].getNumResults(); ++i)
      chain[j-1].getResult(i).replaceAllUsesWith(replacement.getResult(i));
    chain[j-1].erase(); chain[j-1] = replacement;
  }
  for (unsigned j = 1; j+1 < modules.size(); ++j) {
    b.setInsertionPointToEnd(modules[j].getBodyBlock());
    connect(chain[j].getResult(chain[j].getNumResults()-1),
            modules[j].getBodyBlock()->getArgument(modules[j].getNumPorts()-1));
  }
  b.setInsertionPointToEnd(modules[0].getBodyBlock());
  Value outerContext = chain[0].getResult(chain[0].getNumResults()-1);
  connect(field(outerContext,"relaxed"),modules[0].getBodyBlock()->getArgument(*relaxed));
  Value creditStatus = modules[0].getBodyBlock()->getArgument(*credits);
  for (auto n : {"awEmpty","wEmpty"}) connect(field(outerContext,n),field(creditStatus,n));
  connect(field(outerContext,"orderValid"),field(chain[0].getResult(*order),"valid"));
  b.setInsertionPointToEnd(gates.getBodyBlock());
  auto check = b.create<InstanceOp>(loc,helper,"ingressDeadlock");
  connect(check.getResult(0),gates.getBodyBlock()->getArgument(*clock));
  connect(check.getResult(1),gates.getBodyBlock()->getArgument(*reset));
  Value policy = gates.getBodyBlock()->getArgument(gates.getNumPorts()-1);
  const llvm::StringRef policyFields[]{"relaxed","awEmpty","wEmpty","orderValid"};
  for (auto [j,n] : llvm::enumerate(policyFields))
    connect(check.getResult(j+2),field(policy,n));
  const llvm::StringRef enqueueFields[]{"valid","ready"};
  for (auto [j,n] : llvm::enumerate(enqueueFields)) {
    connect(check.getResult(j+6),field(awQueue.getResult(2),n));
    connect(check.getResult(j+8),field(gates.getBodyBlock()->getArgument(*w),n));
  }
  return success();
}

// Multiple models share the wrapper spine. Forward their policy contexts down
// their unique instance paths, introducing orderValid where its original order
// port is still live. No path requires another model's state or queue signals.
static LogicalResult addFASEDIngressDeadlockModel(CircuitOp circuit,unsigned index,
    bool validateOnly,std::string &error) {
  using namespace goldengate;
  auto reject=[&](StringRef message){error=message.str();return failure();};
  const std::string helperName=indexedFASEDName("GGFASEDIngressDeadlock",index);
  const std::string contextName=indexedFASEDName("fased_ingress_deadlock_context",index);
  bool selected=circuit.getName().starts_with("GGSelectedPrint");
  if(circuit.getName()!=(selected?"GGSelectedPrintFASEDIngressIssueWrapper":"GGFASEDIngressIssueWrapper"))return reject("FASED deadlock checks need the active issue wrapper");
  std::map<std::string,FModuleOp> definitions;
  for(auto m:circuit.getOps<FModuleOp>()) {
    if(m.getName()==helperName)return reject("FASED deadlock helper already exists");
    definitions.emplace(m.getName().str(),m);
  }
  auto lookup=[&](StringRef name)->FModuleOp{auto it=definitions.find(name.str());return it==definitions.end()?FModuleOp():it->second;};
  auto top=lookup(circuit.getName()),gates=lookup(indexedFASEDName("GGFASEDIngressAW",index));
  auto engine=lookup(indexedFASEDName("GGFASEDTokenEngine",index));
  if(!top||!gates||!engine)return reject("FASED deadlock checks need their own engine and ingress gates");
  std::map<Operation*,unsigned> memo;std::set<Operation*> active;bool recursive=false;
  std::function<unsigned(FModuleOp)> count=[&](FModuleOp m){
    if(auto it=memo.find(m.getOperation());it!=memo.end())return it->second;
    if(!active.insert(m.getOperation()).second){recursive=true;return 2u;}
    unsigned n=m==gates;
    for(auto inst:m.getOps<InstanceOp>())if(auto child=lookup(inst.getModuleName()))n=std::min(2u,n+count(child));
    active.erase(m.getOperation());memo[m.getOperation()]=n;return n;
  };
  if(count(top)!=1||recursive)return reject("FASED deadlock gates need one live nonrecursive path");
  SmallVector<FModuleOp> modules{top};SmallVector<InstanceOp> chain;
  while(modules.back()!=gates) {
    InstanceOp next;
    for(auto inst:modules.back().getOps<InstanceOp>())if(auto child=lookup(inst.getModuleName());child&&count(child)) {
      if(next)return reject("ambiguous FASED deadlock path");next=inst;
    }
    if(!next)return reject("missing FASED deadlock path");chain.push_back(next);modules.push_back(lookup(next.getModuleName()));
  }
  for(unsigned j=0;j<modules.size();++j) {
    unsigned uses=0;circuit.walk([&](InstanceOp inst){uses+=inst.getModuleName()==modules[j].getName();});
    if(uses!=(j?1u:0u))return reject("FASED deadlock path modules must have unique uses");
    for(auto port:modules[j].getPorts())if(port.name==contextName)return reject("FASED deadlock policy already exists");
  }
  unsigned depth,countWidth;
  if(failed(getFASEDRequestLimitProfile(circuit,engine->getAttrOfType<DictionaryAttr>("goldengate.bridgeConstructor"),depth,countWidth,error)))return failure();
  auto *ctx=circuit.getContext();OpBuilder b(ctx);auto loc=circuit.getLoc();auto bit=UIntType::get(ctx,1,false);
  auto port=[&](FModuleOp m,StringRef name,Type type,Direction direction)->std::optional<unsigned>{
    for(unsigned i=0;i<m.getNumPorts();++i)if(m.getPortName(i)==name && m.getPortType(i)==type && m.getPortDirection(i)==direction)return i;return std::nullopt;
  };
  auto relaxed=port(top,indexedFASEDName("fased_ingress_relaxed",index),bit,Direction::In);
  auto creditsType=BundleType::get(ctx,{{b.getStringAttr("awValue"),false,UIntType::get(ctx,countWidth,false)},
      {b.getStringAttr("wValue"),false,UIntType::get(ctx,countWidth,false)},{b.getStringAttr("awEmpty"),false,bit},
      {b.getStringAttr("wEmpty"),false,bit},{b.getStringAttr("writeReqDone"),false,bit}});
  auto credits=port(top,indexedFASEDName("fased_ingress_credits",index),creditsType,Direction::Out);
  auto orderType=BundleType::get(ctx,{{b.getStringAttr("ready"),true,bit},{b.getStringAttr("valid"),false,bit},{b.getStringAttr("bits"),false,bit}});
  std::optional<unsigned> order,orderNode;
  for(unsigned j=1;j<modules.size();++j)if(auto p=port(modules[j],indexedFASEDName("fased_ingress_order",index),orderType,Direction::Out)){order=p;orderNode=j;break;}
  auto clock=port(gates,"clock",ClockType::get(ctx),Direction::In),reset=port(gates,"reset",bit,Direction::In);
  std::optional<unsigned> w;
  for(unsigned i=0;i<gates.getNumPorts();++i)if(gates.getPortName(i)=="w_enq" && gates.getPortDirection(i)==Direction::Out)w=i;
  InstanceOp awQueue;
  for(auto inst:gates.getOps<InstanceOp>())if(inst.getName()=="awQueue" && inst.getModuleName()==indexedFASEDName("GGFASEDIngressAWQueue"+std::to_string(depth),index))awQueue=inst;
  auto token=[&](Type type){auto t=dyn_cast<BundleType>(type);return t && t.getElements().size()==3 && t.getElements()[0].name=="ready" && t.getElements()[0].isFlip && t.getElements()[0].type==bit && t.getElements()[1].name=="valid" && !t.getElements()[1].isFlip && t.getElements()[1].type==bit;};
  if(!relaxed||!credits||!order||!orderNode||!clock||!reset||!w||!awQueue||!token(gates.getPortType(*w))||!token(awQueue.getResult(2).getType()))return reject("FASED deadlock policy/status/queue boundaries differ");
  if(validateOnly)return success();
  // The assertion equations are shared verbatim with the legacy source oracle.
  b.setInsertionPointToEnd(circuit.getBodyBlock());
  SmallVector<PortInfo> hp{{b.getStringAttr("clock"),ClockType::get(ctx),Direction::In}};
  for (auto n : {"reset","relaxed","awEmpty","wEmpty","orderValid",
                 "awValid","awReady","wValid","wReady"})
    hp.push_back({b.getStringAttr(n),bit,Direction::In});
  auto helper = b.create<FModuleOp>(loc,b.getStringAttr(helperName),
      ConventionAttr::get(ctx,Convention::Internal),hp);
  b.setInsertionPointToStart(helper.getBodyBlock());
  auto arg = [&](unsigned i) { return helper.getBodyBlock()->getArgument(i); };
  auto neg = [&](Value v)->Value { return b.create<NotPrimOp>(loc,v); };
  auto both = [&](Value a,Value z)->Value { return b.create<AndPrimOp>(loc,a,z); };
  Value enabled = neg(arg(1));
  for (auto [valid,ready,empty,message] : {
      std::tuple<unsigned,unsigned,unsigned,llvm::StringRef>{8,9,4,
        "DEADLOCK: Timing model requests w enqueue, but wQueue is full and cannot drain"},
      {6,7,3,"DEADLOCK: Timing model requests aw enqueue, but is awQueue is full and cannot drain"}}) {
    Value cannotDrain = b.create<MuxPrimOp>(loc,arg(2),arg(empty),neg(arg(5)));
    Value permitted = neg(both(both(arg(valid),neg(arg(ready))),cannotDrain));
    b.create<AssertOp>(loc,arg(0),permitted,enabled,message,ValueRange{},"");
  }

  auto field=[&](Value v,StringRef name)->Value{return b.create<SubfieldOp>(loc,v,name);};
  auto connect=[&](Value d,Value v){b.create<StrictConnectOp>(loc,d,v);};
  auto contextType=[&](bool withOrder){
    SmallVector<BundleType::BundleElement> fields;
    for(StringRef name:{"relaxed","awEmpty","wEmpty"})fields.push_back({b.getStringAttr(name),false,bit});
    if(withOrder)fields.push_back({b.getStringAttr("orderValid"),false,bit});return BundleType::get(ctx,fields);
  };
  for(unsigned j=modules.size()-1;j>0;--j) {
    SmallVector<std::pair<unsigned,PortInfo>> added{{modules[j].getNumPorts(),PortInfo(b.getStringAttr(contextName),contextType(j>=*orderNode),Direction::In)}};
    modules[j].insertPorts(added);auto replacement=chain[j-1].cloneAndInsertPorts(added);
    for(unsigned i=0;i<chain[j-1].getNumResults();++i)chain[j-1].getResult(i).replaceAllUsesWith(replacement.getResult(i));
    chain[j-1].erase();chain[j-1]=replacement;
  }
  for(unsigned j=0;j<chain.size();++j) {
    b.setInsertionPointToEnd(modules[j].getBodyBlock());auto dest=chain[j].getResult(chain[j].getNumResults()-1);
    Value source=j?modules[j].getArgument(modules[j].getNumPorts()-1):Value();
    for(StringRef name:{"relaxed","awEmpty","wEmpty"}) {
      Value value=j?field(source,name):name=="relaxed"?top.getArgument(*relaxed):field(top.getArgument(*credits),name);connect(field(dest,name),value);
    }
    if(j+1==*orderNode)connect(field(dest,"orderValid"),field(chain[j].getResult(*order),"valid"));
    else if(j+1>*orderNode)connect(field(dest,"orderValid"),field(source,"orderValid"));
  }
  b.setInsertionPointToEnd(gates.getBodyBlock());auto check=b.create<InstanceOp>(loc,helper,"ingressDeadlock");
  connect(check.getResult(0),gates.getArgument(*clock));connect(check.getResult(1),gates.getArgument(*reset));auto policy=gates.getArgument(gates.getNumPorts()-1);
  unsigned offset=2;for(StringRef name:{"relaxed","awEmpty","wEmpty","orderValid"})connect(check.getResult(offset++),field(policy,name));
  const llvm::StringRef enqueueFields[]{"valid","ready"};
  for(auto [j,name]:llvm::enumerate(enqueueFields)) {
    connect(check.getResult(j+6),field(awQueue.getResult(2),name));
    connect(check.getResult(j+8),field(gates.getArgument(*w),name));
  }
  return success();
}
LogicalResult goldengate::addFASEDIngressDeadlock(CircuitOp circuit,std::string &error) {
  unsigned count;if(failed(getFASEDModelCount(circuit,count,error)))return failure();
  if(count==1)return addFASEDIngressDeadlockLegacy(circuit,error);
  for(unsigned i=0;i<count;++i)if(failed(addFASEDIngressDeadlockModel(circuit,i,true,error)))return failure();
  for(unsigned i=0;i<count;++i)if(failed(addFASEDIngressDeadlockModel(circuit,i,false,error)))return failure();return success();
}
