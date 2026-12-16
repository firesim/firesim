// See LICENSE for license details.
#include "goldengate/FAMEPipeChannel.h"
#include "goldengate/AnnotationClasses.h"
#include "goldengate/TargetUtils.h"
#include "goldengate/RetainedAnnotationTargets.h"
#include "circt/Dialect/FIRRTL/FIRRTLAnnotations.h"
#include "circt/Dialect/HW/HWTypeInterfaces.h"
#include "mlir/IR/Builders.h"
#include "llvm/ADT/APSInt.h"
#include "llvm/ADT/BitVector.h"
#include "llvm/Support/SHA256.h"
#include "llvm/Support/raw_ostream.h"
#include <climits>
#include <functional>
#include <map>
#include <set>
#include "goldengate/TokenIrrevocability.h"

using namespace circt::firrtl;
using namespace mlir;

namespace {
constexpr llvm::StringLiteral wrapperName = "GGFAMEPipeWrapper";

// PipeChannel(gen) stores integer leaves without changing their types. In
// particular UInt<0> still carries valid/ready tokens (present in the SFC U250
// oracle). Clock/reset/analog leaves, flips, consts and unknown widths cannot
// be transported by this data queue.
bool isPayloadType(FIRRTLBaseType type) {
  if (!type || !type.isRegisterType())
    return false;
  auto width = getBitWidth(type);
  if (!width || *width > INT32_MAX)
    return false;
  if (auto integer = dyn_cast<IntType>(type))
    return integer.getWidthOrSentinel() >= 0;
  if (auto bundle = dyn_cast<BundleType>(type))
    return llvm::all_of(bundle.getElements(), [](BundleType::BundleElement e) {
      return isPayloadType(e.type);
    });
  if (auto vector = dyn_cast<FVectorType>(type))
    return isPayloadType(vector.getElementType());
  return false;
}

std::string pipeModuleName(FIRRTLBaseType type, unsigned latency) {
  std::string name = "GGFAMEPipe";
  // Preserve legacy UInt module names. Type, not packed width, identifies a
  // definition: equal-width SInt/UInt and differently shaped aggregates must
  // not share incompatible ports. Hash the full printed type deterministically.
  if (auto integer = dyn_cast<UIntType>(type))
    name += std::to_string(integer.getWidthOrSentinel());
  else if (auto integer = dyn_cast<SIntType>(type))
    name += "S" + std::to_string(integer.getWidthOrSentinel());
  else {
    std::string spelling;
    llvm::raw_string_ostream stream(spelling);
    stream << type;
    llvm::SHA256 hash;
    hash.update(spelling);
    name += "T";
    for (uint8_t byte : hash.final()) {
      name += "0123456789abcdef"[byte >> 4];
      name += "0123456789abcdef"[byte & 15];
    }
  }
  return name + (latency == 0 ? "_L0" : "");
}

struct BoundaryPipe {
  std::string name;
  unsigned port;
  FIRRTLBaseType payload;
  unsigned latency;
  unsigned sourcePort; // Shared target output or primary bridge input.
  bool targetSource;
  bool loopback;
};

// Resolve the post-FAME payload target to a live CIRCT port. Channel clock
// metadata belongs to the target clock domain; these queues use hostClock.
LogicalResult findBoundaryPipes(CircuitOp circuit, FModuleOp &top,
                                SmallVectorImpl<BoundaryPipe> &pipes,
                                std::string &error) {
  for (Operation &op : circuit.getBodyBlock()->getOperations())
    if (auto module = dyn_cast<FModuleOp>(&op);
        module && module.getName() == circuit.getName())
      top = module;
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!top || !raw) {
    error = "PipeChannel construction needs a top module and retained annotations";
    return failure();
  }
  std::set<unsigned> usedSinks;
  std::set<std::string> usedNames;
  auto bit = UIntType::get(circuit.getContext(), 1, false);
  for (Attribute attr : raw) {
    Annotation annotation(attr);
    if (!annotation.isClass(goldengate::AnnotationClasses::ChannelConnection))
      continue;
    auto info = annotation.getMember<DictionaryAttr>("channelInfo");
    if (!info || info.getAs<StringAttr>("class") !=
                     goldengate::AnnotationClasses::PipeChannel)
      continue;
    auto name = annotation.getMember<StringAttr>("globalName");
    auto latency = info.getAs<IntegerAttr>("latency");
    if (!name || name.getValue().empty() || !latency ||
        latency.getInt() < 0 || latency.getInt() > 1) {
      error = "PipeChannel requires a name and latency zero or one";
      return failure();
    }
    auto sources = annotation.getMember<ArrayAttr>("sources");
    auto sinks = annotation.getMember<ArrayAttr>("sinks");
    bool hasSource = sources && !sources.empty();
    bool hasSink = sinks && !sinks.empty();
    if (!hasSource && !hasSink) {
      error = "PipeChannel " + name.getValue().str() + " has no endpoint";
      return failure();
    }
    auto resolvePort = [&](ArrayAttr endpoints, Direction direction,
                           unsigned &port, FIRRTLBaseType &payload) -> LogicalResult {
      if (endpoints.empty()) {
        error = "PipeChannel " + name.getValue().str() +
                " requires one complete payload per endpoint";
        return failure();
      }
      auto spelling = dyn_cast<StringAttr>(endpoints[0]);
      auto target = spelling ? goldengate::resolveAnnotationTarget(
                                   circuit, spelling.getValue(), error)
                             : std::nullopt;
      if (!target || target->module != top || !target->port) {
        error = "PipeChannel " + name.getValue().str() +
                " payload must resolve to a top-level port: " + error;
        return failure();
      }
      port = *target->port;
      auto type = dyn_cast<BundleType>(top.getPortType(port));
      auto ready = type ? type.getElementIndex("ready") : std::nullopt;
      auto valid = type ? type.getElementIndex("valid") : std::nullopt;
      auto bits = type ? type.getElementIndex("bits") : std::nullopt;
      payload = bits ? type.getElements()[*bits].type : FIRRTLBaseType();
      if (!type || type.getElements().size() != 3 || !ready || !valid ||
          !bits || !isPayloadType(payload) || !getBitWidth(payload) ||
          !type.getElements()[*ready].isFlip ||
          type.getElements()[*valid].isFlip || type.getElements()[*bits].isFlip ||
          type.getElements()[*ready].type != bit ||
          type.getElements()[*valid].type != bit ||
          top.getPortDirection(port) != direction) {
        error = "PipeChannel " + name.getValue().str() +
                " requires a passive integer Decoupled payload target with matching direction";
        return failure();
      }
      if (endpoints.size() == 1) {
        if (target->fieldID == type.getFieldID(*bits)) return success();
      } else if (auto bundle = dyn_cast<BundleType>(payload);
                 bundle && bundle.getElements().size() == endpoints.size()) {
        // SFC retains the ordered ground fields after hostDecouplingRenames.
        // A complete field list denotes one token, not one pipe per leaf.
        // Verify coverage and order against the actual payload type before
        // using the containing port's complete handshake and payload.
        bool complete = true;
        for (auto [index, endpoint] : llvm::enumerate(endpoints)) {
          auto spelling = dyn_cast<StringAttr>(endpoint);
          auto leaf = spelling ? goldengate::resolveAnnotationTarget(
                                      circuit, spelling.getValue(), error)
                               : std::nullopt;
          complete &= leaf && leaf->module == top && leaf->port == port &&
              isa<UIntType, SIntType>(bundle.getElements()[index].type) &&
              leaf->fieldID == type.getFieldID(*bits) + bundle.getFieldID(index);
        }
        if (complete) return success();
      }
      error = "PipeChannel " + name.getValue().str() +
              " requires a complete ordered payload field sequence";
      return failure();
    };
    unsigned sourcePort = 0, sinkPort = 0;
    FIRRTLBaseType sourceType, sinkType;
    if ((hasSource && failed(resolvePort(sources, Direction::Out, sourcePort, sourceType))) ||
        (hasSink && failed(resolvePort(sinks, Direction::In, sinkPort, sinkType))))
      return failure();
    if ((hasSource && hasSink && sourceType != sinkType) ||
        (hasSink && !usedSinks.insert(sinkPort).second) ||
        !usedNames.insert(name.getValue().str()).second) {
      error = "PipeChannel " + name.getValue().str() +
              " has incompatible endpoints or repeats a sink or name";
      return failure();
    }
    unsigned port = hasSink ? sinkPort : sourcePort;
    pipes.push_back({name.getValue().str(), port, hasSource ? sourceType : sinkType,
                     static_cast<unsigned>(latency.getUInt()),
                     hasSource ? sourcePort : port, hasSource, hasSource && hasSink});
  }
  // SimWrapper forks one source into independent queues. Bridge sources
  // select the first sink's external input; target sources share a live port.
  std::map<std::string, unsigned> byName;
  for (auto [i, pipe] : llvm::enumerate(pipes)) byName.emplace(pipe.name, i);
  std::set<unsigned> grouped;
  std::map<unsigned, unsigned> groupPrimary;
  for (Attribute attr : raw) {
    Annotation annotation(attr);
    if (!annotation.isClass(goldengate::AnnotationClasses::ChannelFanout))
      continue;
    auto names = annotation.getMember<ArrayAttr>("channelNames");
    if (!names || names.empty()) {
      error = "PipeChannel fanout needs nonempty channelNames";
      return failure();
    }
    SmallVector<unsigned> members;
    for (Attribute name : names) {
      auto spelling = dyn_cast<StringAttr>(name);
      auto found = spelling ? byName.find(spelling.getValue().str()) : byName.end();
      if (found == byName.end() || !grouped.insert(found->second).second) {
        error = "PipeChannel fanout has a missing or repeated channel";
        return failure();
      }
      members.push_back(found->second);
    }
    auto &primary = pipes[members.front()];
    for (unsigned index : members) {
      auto &pipe = pipes[index];
      if (pipe.targetSource != primary.targetSource ||
          pipe.payload != primary.payload ||
          (pipe.targetSource && pipe.sourcePort != primary.sourcePort)) {
        error = "PipeChannel fanout needs one source direction, identical payloads and a shared target source";
        return failure();
      }
      groupPrimary[index] = members.front();
      if (!pipe.targetSource) pipe.sourcePort = primary.port;
    }
  }
  std::map<unsigned, SmallVector<unsigned>> targetGroups;
  for (auto [index, pipe] : llvm::enumerate(pipes))
    if (pipe.targetSource) targetGroups[pipe.sourcePort].push_back(index);
  for (const auto &[port, members] : targetGroups) {
    for (unsigned index : members) {
      if (members.size() > 1 &&
          (!grouped.count(index) || !grouped.count(members.front()) ||
           groupPrimary.at(index) != groupPrimary.at(members.front()))) {
        error = "shared target PipeChannel source needs a fanout annotation";
        return failure();
      }
    }
  }
  return success();
}
} // namespace

LogicalResult goldengate::addFAMEPipeChannel(CircuitOp circuit,
                                             unsigned payloadWidth,
                                             unsigned latency,
                                             std::string &error) {
  return addFAMEPipeChannel(circuit,
      UIntType::get(circuit.getContext(), payloadWidth, false), latency, error);
}

LogicalResult goldengate::addFAMEPipeChannel(CircuitOp circuit,
                                             FIRRTLBaseType data,
                                             unsigned latency,
                                             std::string &error) {
  auto width = data ? getBitWidth(data) : std::nullopt;
  if (!isPayloadType(data) || !width || latency > 1) {
    error = "PipeChannel requires a passive integer payload with known widths and latency zero or one";
    return failure();
  }
  auto *context = circuit.getContext();
  std::string name = pipeModuleName(data, latency);
  for (Operation &op : circuit.getBodyBlock()->getOperations())
    if (auto module = dyn_cast<FModuleLike>(&op);
        module && module.getModuleName() == name) {
      error = "PipeChannel module already exists";
      return failure();
    }
  auto bit = UIntType::get(context, 1, false);
  auto clock = ClockType::get(context);
  SmallVector<PortInfo> ports{
      {StringAttr::get(context, "clock"), clock, Direction::In},
      {StringAttr::get(context, "reset"), bit, Direction::In},
      {StringAttr::get(context, "io_in_ready"), bit, Direction::Out},
      {StringAttr::get(context, "io_in_valid"), bit, Direction::In},
      {StringAttr::get(context, "io_in_bits"), data, Direction::In},
      {StringAttr::get(context, "io_out_ready"), bit, Direction::In},
      {StringAttr::get(context, "io_out_valid"), bit, Direction::Out},
      {StringAttr::get(context, "io_out_bits"), data, Direction::Out}};
  OpBuilder builder(circuit.getBodyBlock(), circuit.getBodyBlock()->begin());
  auto pipe = builder.create<FModuleOp>(
      circuit.getLoc(), StringAttr::get(context, name),
      ConventionAttr::get(context, Convention::Internal), ports);
  builder.setInsertionPointToStart(pipe.getBodyBlock());
  auto arg = [&](unsigned index) { return pipe.getBodyBlock()->getArgument(index); };
  Location loc = pipe.getLoc();
  Value zero = builder.create<ConstantOp>(loc, bit, APInt(1, 0));
  assertTokenIrrevocable(
      circuit, builder, loc, arg(0), arg(1), arg(3), arg(4), arg(2), "input");
  Value initializing, zeroData;
  if (latency == 1) {
    // Match 0.U.asTypeOf(gen), including signed and aggregate payloads.
    auto zeroType = UIntType::get(context, *width, false);
    Value packedZero = builder.create<ConstantOp>(
        loc, zeroType, APInt(*width, 0));
    zeroData = data == zeroType
                   ? packedZero
                   : builder.create<BitCastOp>(loc, data, packedZero).getResult();
    initializing = builder.create<RegOp>(loc, bit, arg(0), "initializing").getResult();
  }
  Value valid0 = builder.create<RegResetOp>(loc, bit, arg(0), arg(1), zero,
                                           "valid_0").getResult();
  Value valid1 = builder.create<RegResetOp>(loc, bit, arg(0), arg(1), zero,
                                           "valid_1").getResult();
  Value bits0 = builder.create<RegOp>(loc, data, arg(0), "bits_0").getResult();
  Value bits1 = builder.create<RegOp>(loc, data, arg(0), "bits_1").getResult();

  // ShiftQueue(2) does not accept an enqueue when its second slot is full.
  Value enqReady = builder.create<NotPrimOp>(loc, valid1);
  Value enqValid = arg(3);
  Value inReady = enqReady;
  Value enqBits = arg(4);
  if (latency == 1) {
    enqValid = builder.create<OrPrimOp>(loc, initializing, arg(3));
    Value notInit = builder.create<NotPrimOp>(loc, initializing);
    inReady = builder.create<AndPrimOp>(loc, notInit, enqReady);
    enqBits = builder.create<MuxPrimOp>(loc, initializing, zeroData, arg(4));
    builder.create<StrictConnectOp>(loc, initializing, arg(1));
  }
  Value fire = builder.create<AndPrimOp>(loc, enqReady, enqValid);
  builder.create<StrictConnectOp>(loc, arg(2), inReady);
  builder.create<StrictConnectOp>(loc, arg(6), valid0);
  builder.create<StrictConnectOp>(loc, arg(7), bits0);
  Value fireOrValid1 = builder.create<OrPrimOp>(loc, fire, valid1);
  Value notValid0 = builder.create<NotPrimOp>(loc, valid0);
  Value write0NoDeq = builder.create<AndPrimOp>(loc, fire, notValid0);
  Value write0 = builder.create<MuxPrimOp>(loc, arg(5), fireOrValid1,
                                          write0NoDeq);
  Value nextValid0 = builder.create<MuxPrimOp>(
      loc, arg(5), fireOrValid1,
      builder.create<OrPrimOp>(loc, fire, valid0).getResult());
  builder.create<StrictConnectOp>(loc, valid0, nextValid0);
  Value shiftedBits = builder.create<MuxPrimOp>(loc, valid1, bits1, enqBits);
  builder.create<StrictConnectOp>(loc, bits0,
                                  builder.create<MuxPrimOp>(loc, write0,
                                                            shiftedBits, bits0));

  Value fireAndValid0 = builder.create<AndPrimOp>(loc, fire, valid0);
  Value fireAndValid1 = builder.create<AndPrimOp>(loc, fire, valid1);
  Value notValid1 = builder.create<NotPrimOp>(loc, valid1);
  Value write1NoDeq = builder.create<AndPrimOp>(loc, fireAndValid0, notValid1);
  Value write1 = builder.create<MuxPrimOp>(loc, arg(5), fireAndValid1,
                                          write1NoDeq);
  Value nextValid1 = builder.create<MuxPrimOp>(
      loc, arg(5), fireAndValid1,
      builder.create<OrPrimOp>(loc, fireAndValid0, valid1).getResult());
  builder.create<StrictConnectOp>(loc, valid1, nextValid1);
  builder.create<StrictConnectOp>(loc, bits1,
                                  builder.create<MuxPrimOp>(loc, write1,
                                                            enqBits, bits1));
  return success();
}

LogicalResult goldengate::addFAMEBoundaryPipeChannels(CircuitOp circuit,
                                                      std::string &error) {
  FModuleOp target;
  SmallVector<BoundaryPipe> channels;
  if (failed(findBoundaryPipes(circuit, target, channels, error)))
    return failure();
  std::map<std::string, std::pair<FIRRTLBaseType, unsigned>> definitions;
  for (const auto &channel : channels)
    definitions.emplace(pipeModuleName(channel.payload, channel.latency),
                        std::make_pair(channel.payload, channel.latency));
  // Check all symbol collisions before changing the circuit.
  for (Operation &op : circuit.getBodyBlock()->getOperations())
    if (auto module = dyn_cast<FModuleLike>(&op))
      for (const auto &[name, definition] : definitions)
        if (module.getModuleName() == name) {
          error = "PipeChannel module already exists: " +
                  module.getModuleName().str();
          return failure();
        }
  for (const auto &[name, definition] : definitions)
    if (failed(addFAMEPipeChannel(circuit, definition.first, definition.second,
                                  error)))
      return failure();
  return success();
}

LogicalResult goldengate::addFAMEPipeWrapper(CircuitOp circuit,
                                            std::string &error) {
  FModuleOp target;
  SmallVector<BoundaryPipe> channels;
  if (failed(findBoundaryPipes(circuit, target, channels, error)))
    return failure();
  SmallVector<FModuleOp> pipes;
  for (const auto &channel : channels) {
    FModuleOp pipe;
    for (Operation &op : circuit.getBodyBlock()->getOperations())
      if (auto module = dyn_cast<FModuleOp>(&op);
          module && module.getName() ==
                        pipeModuleName(channel.payload, channel.latency))
        pipe = module;
    if (!pipe) {
      error = "wrapper is missing a PipeChannel module for " + channel.name;
      return failure();
    }
    // The wrapper's positional connects are the SimWrapper PipeChannel ABI.
    // A symbol match alone is insufficient: preflight the complete typed
    // interface before creating any wrapper or instance operation.
    auto *context = circuit.getContext();
    auto bit = UIntType::get(context, 1, false);
    SmallVector<Type> types{ClockType::get(context), bit, bit, bit,
                           channel.payload, bit, bit, channel.payload};
    StringRef names[] = {"clock", "reset", "io_in_ready", "io_in_valid",
                         "io_in_bits", "io_out_ready", "io_out_valid",
                         "io_out_bits"};
    bool compatible = pipe.getNumPorts() == types.size();
    for (unsigned i = 0; compatible && i < types.size(); ++i)
      compatible = pipe.getPortName(i) == names[i] &&
          pipe.getPortType(i) == types[i] &&
          pipe.getPortDirection(i) ==
              ((i == 2 || i == 6 || i == 7) ? Direction::Out : Direction::In);
    if (!compatible) {
      error = "PipeChannel interface differs from boundary payload for " +
              channel.name;
      return failure();
    }
    pipes.push_back(pipe);
  }
  for (Operation &op : circuit.getBodyBlock()->getOperations())
    if (auto module = dyn_cast<FModuleLike>(&op);
        module && module.getModuleName() == wrapperName) {
      error = "PipeChannel wrapper already exists";
      return failure();
    }
  std::optional<unsigned> clockPort, resetPort;
  for (unsigned i = 0, n = target.getNumPorts(); i < n; ++i) {
    auto name = target.getPortName(i);
    if (name == "hostClock")
      clockPort = i;
    else if (name == "hostReset")
      resetPort = i;
  }
  if (!clockPort || !resetPort ||
      target.getPortDirection(*clockPort) != Direction::In ||
      target.getPortDirection(*resetPort) != Direction::In ||
      !isa<ClockType>(target.getPortType(*clockPort)) ||
      target.getPortType(*resetPort) !=
          UIntType::get(circuit.getContext(), 1, false)) {
    error = "PipeChannel wrapper lacks host clock or reset controls";
    return failure();
  }
  auto targetPorts = target.getPorts();
  std::set<unsigned> secondaryPorts;
  std::set<unsigned> exposedSources;
  std::map<unsigned, unsigned> externalDrivers;
  for (auto [index, channel] : llvm::enumerate(channels)) {
    if (channel.targetSource && !channel.loopback) {
      exposedSources.insert(channel.sourcePort);
      // ChannelizedWrapperIO deduplicates identical output targets. Scala
      // connects every alias queue to that output in channel order; the last
      // connect supplies its bits/valid. All queues read the shared ready.
      externalDrivers[channel.sourcePort] = index;
    }
    if (channel.loopback ||
        (!channel.targetSource && channel.port != channel.sourcePort))
      secondaryPorts.insert(channel.port);
  }
  for (const auto &channel : channels)
    if (channel.targetSource && !exposedSources.count(channel.sourcePort))
      secondaryPorts.insert(channel.sourcePort);
  SmallVector<PortInfo> ports;
  std::map<unsigned, unsigned> wrapperPorts;
  for (auto [i, port] : llvm::enumerate(targetPorts)) {
    if (secondaryPorts.count(i)) continue;
    wrapperPorts.emplace(i, ports.size());
    ports.push_back(port);
  }
  OpBuilder builder(circuit.getBodyBlock(), circuit.getBodyBlock()->begin());
  auto wrapper = builder.create<FModuleOp>(
      circuit.getLoc(), StringAttr::get(circuit.getContext(), wrapperName),
      target.getConventionAttr(), ports);
  builder.setInsertionPointToStart(wrapper.getBodyBlock());
  Location loc = wrapper.getLoc();
  auto child = builder.create<InstanceOp>(loc, target, "target_FAMETop");
  for (unsigned i = 0, n = targetPorts.size(); i < n; ++i) {
    bool isChannelPort = false;
    for (const auto &channel : channels)
      isChannelPort |= i == channel.port || i == channel.sourcePort;
    if (isChannelPort)
      continue;
    Value external = wrapper.getBodyBlock()->getArgument(wrapperPorts.at(i));
    Value internal = child.getResult(i);
    if (target.getPortDirection(i) == Direction::In)
      builder.create<ConnectOp>(loc, internal, external);
    else
      builder.create<ConnectOp>(loc, external, internal);
  }
  auto field = [&](Value bundle, llvm::StringRef name) {
    return builder.create<SubfieldOp>(loc, bundle, name).getResult();
  };
  SmallVector<InstanceOp> queues;
  std::map<unsigned, SmallVector<unsigned>> groups;
  for (auto [index, channel] : llvm::enumerate(channels)) {
    auto queue = builder.create<InstanceOp>(loc, pipes[index],
                                             "PipeChannel_" + channel.name);
    queues.push_back(queue);
    groups[channel.sourcePort].push_back(index);
    Value internal = child.getResult(channel.port);
    Value sink = channel.targetSource && !channel.loopback
                     ? wrapper.getArgument(wrapperPorts.at(channel.port))
                     : internal;
    builder.create<ConnectOp>(loc, queue.getResult(0),
                              wrapper.getArgument(wrapperPorts.at(*clockPort)));
    builder.create<ConnectOp>(loc, queue.getResult(1),
                              wrapper.getArgument(wrapperPorts.at(*resetPort)));
    builder.create<ConnectOp>(loc, queue.getResult(5), field(sink, "ready"));
    if (!channel.targetSource || channel.loopback ||
        externalDrivers.at(channel.sourcePort) == index) {
      builder.create<ConnectOp>(loc, field(sink, "valid"), queue.getResult(6));
      builder.create<ConnectOp>(loc, field(sink, "bits"), queue.getResult(7));
    }
  }
  for (const auto &[port, members] : groups) {
    Value source = target.getPortDirection(port) == Direction::Out
                       ? child.getResult(port)
                       : wrapper.getArgument(wrapperPorts.at(port));
    Value sourceValid = field(source, "valid");
    Value sourceBits = field(source, "bits");
    Value ready;
    for (unsigned index : members) {
      Value laneReady = queues[index].getResult(2);
      ready = ready ? builder.create<AndPrimOp>(loc, ready, laneReady).getResult()
                    : laneReady;
    }
    builder.create<ConnectOp>(loc, field(source, "ready"), ready);
    for (unsigned index : members) {
      // DecoupledHelper.fire(q.ready) excludes that queue's own ready.
      // Every enqueue handshake is consequently the same atomic broadcast,
      // without creating a ready-to-valid feedback dependency on that queue.
      Value valid = sourceValid;
      for (unsigned peer : members)
        if (peer != index)
          valid = builder.create<AndPrimOp>(loc, valid, queues[peer].getResult(2));
      builder.create<ConnectOp>(loc, queues[index].getResult(3), valid);
      builder.create<ConnectOp>(loc, queues[index].getResult(4), sourceBits);
    }
  }
  return success();
}

LogicalResult goldengate::activateFAMEPipeWrapper(CircuitOp circuit,
                                                 std::string &error) {
  std::string oldName = circuit.getName().str();
  if (oldName == wrapperName) {
    error = "PipeChannel wrapper is already active";
    return failure();
  }
  FModuleLike wrapper;
  for (Operation &op : circuit.getBodyBlock()->getOperations())
    if (auto module = dyn_cast<FModuleLike>(&op);
        module && module.getModuleName() == wrapperName)
      wrapper = module;
  if (!wrapper) {
    error = "PipeChannel wrapper module is missing";
    return failure();
  }
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  if (!raw) {
    error = "PipeChannel activation requires retained annotations";
    return failure();
  }
  auto *context = circuit.getContext();
  std::string oldCircuit = "~" + oldName;
  std::string newCircuit = "~" + wrapperName.str();
  std::string oldModule = "|" + oldName;
  std::string newModule = "|" + wrapperName.str();
  auto externalRenames = wrapper->getAttrOfType<DictionaryAttr>("goldengate.externalTargetRenames");
  std::set<std::string> internalTargets;
  if (auto targets = wrapper->getAttrOfType<ArrayAttr>("goldengate.internalTargets"))
    for (auto target : targets)
      internalTargets.insert(cast<StringAttr>(target).getValue().str());
  std::set<std::string> innerOnlyPorts;
  for (auto module : circuit.getOps<FModuleOp>())
    if (module.getName() == oldName)
      for (auto port : module.getPorts())
        if (!llvm::any_of(wrapper.getPorts(), [&](const PortInfo &external) {
              return external.name == port.name;
            })) innerOnlyPorts.insert(port.name.getValue().str());
  auto retarget = [&](StringAttr string, bool targetDomain) -> StringAttr {
      // Filtered payload leaves remain on the retained target, even when their
      // spelling coincides with a normalized external leaf.
      targetDomain |= internalTargets.count(string.getValue().str()) != 0;
      if (!targetDomain && externalRenames)
        if (auto replacement = externalRenames.getAs<StringAttr>(string.getValue()))
          string = replacement;
      llvm::StringRef value = string.getValue();
      if (value == oldCircuit)
        return StringAttr::get(context, newCircuit);
      if (!value.starts_with(oldCircuit + "|"))
        return string;
      std::string suffix = value.drop_front(oldName.size() + 1).str();
      if (suffix == oldModule)
        return StringAttr::get(context, newCircuit + newModule);
      if (!targetDomain && llvm::StringRef(suffix).starts_with(oldModule + ">")) {
        auto reference = llvm::StringRef(suffix).drop_front(oldModule.size() + 1);
        auto portName = reference.take_front(reference.find_first_of(".["));
        bool exposed = !innerOnlyPorts.count(portName.str());
        // Secondary fanout sinks stay on the retained inner target. They are
        // fed by independent queues, not external wrapper inputs.
        if (exposed) suffix.replace(0, oldModule.size() + 1, newModule + ">");
      }
      return StringAttr::get(context, newCircuit + suffix);
  };
  SmallVector<Attribute> annotations;
  for (Attribute attr : raw) {
    Annotation original(attr);
    Annotation updated(goldengate::mapRetainedAnnotationTargets(attr,
        [&](StringAttr value) { return retarget(value, false); }));
    // Preserve the existing member-specific target-domain policy. Applying
    // it to values globally would misclassify the same spelling appearing in
    // both a bridge endpoint and an associated target clock.
    if (original.isClass(AnnotationClasses::ChannelConnection)) {
      if (auto clock = original.getMember<StringAttr>("clock"))
        updated.setMember("clock", retarget(clock, true));
      auto sources = original.getMember<ArrayAttr>("sources");
      auto sinks = original.getMember<ArrayAttr>("sinks");
      if (sources && !sources.empty() && sinks && !sinks.empty())
        for (StringRef member : {"sources", "sinks"}) {
          SmallVector<Attribute> targets;
          for (auto value : original.getMember<ArrayAttr>(member))
            targets.push_back(isa<StringAttr>(value) ?
                retarget(cast<StringAttr>(value), true) : value);
          updated.setMember(member, ArrayAttr::get(context, targets));
        }
    }
    annotations.push_back(updated.getAttr());
  }
  circuit->setAttr("rawAnnotations", ArrayAttr::get(context, annotations));
  circuit.setName(wrapperName);
  return success();
}

LogicalResult goldengate::channelizeFAMEBridgeLoopbacks(
    CircuitOp circuit, unsigned &converted, std::string &error) {
  converted = 0;
  FModuleOp top;
  for (auto module : circuit.getOps<FModuleOp>())
    if (module.getName() == circuit.getName()) top = module;
  auto raw = circuit->getAttrOfType<ArrayAttr>("rawAnnotations");
  auto reject = [&](const std::string &message) {
    error = "bridge loopback " + message;
    return failure();
  };
  if (!top || !raw) return reject("requires a top module and annotations");
  auto *ctx = circuit.getContext();
  auto bit = UIntType::get(ctx, 1);
  struct Channel {
    std::string name, newName;
    bool source;
    SmallVector<unsigned> ports;
    SmallVector<std::string> fields;
    BundleType type;
    std::optional<PortInfo> info;
    Value value;
  };
  std::vector<Channel> channels;
  // Model channels already refer to .bits and are deliberately excluded.
  // Clock channels and inner model-loopback targets are not bridge paths.
  for (Attribute attr : raw) {
    Annotation annotation(attr);
    if (!annotation.isClass(AnnotationClasses::ChannelConnection)) continue;
    auto info = annotation.getMember<DictionaryAttr>("channelInfo");
    auto kind = info ? info.getAs<StringAttr>("class") : StringAttr{};
    if (!kind || (kind.getValue() != AnnotationClasses::PipeChannel &&
                  kind.getValue() != AnnotationClasses::DecoupledForwardChannel &&
                  kind.getValue() != AnnotationClasses::DecoupledReverseChannel)) continue;
    auto source = annotation.getMember<ArrayAttr>("sources");
    auto sink = annotation.getMember<ArrayAttr>("sinks");
    bool hasSource = source && !source.empty();
    bool hasSink = sink && !sink.empty();
    if (hasSource == hasSink) continue;
    auto name = annotation.getMember<StringAttr>("globalName");
    if (!name || name.getValue().empty()) continue;
    Channel candidate;
    candidate.name = name.getValue().str();
    candidate.source = hasSource;
    bool complete = true;
    for (auto endpoint : hasSource ? source : sink) {
      auto spelling = dyn_cast<StringAttr>(endpoint);
      std::string ignored;
      auto target = spelling ? resolveAnnotationTarget(circuit, spelling.getValue(), ignored)
                             : std::nullopt;
      if (!target || target->module != top || !target->port ||
          (target->fieldID && *target->fieldID != 0) ||
          top.getPortDirection(*target->port) !=
              (hasSource ? Direction::Out : Direction::In)) {
        complete = false;
        break;
      }
      candidate.ports.push_back(*target->port);
    }
    if (complete) channels.push_back(std::move(candidate));
  }
  struct Driver { unsigned input; Operation *connect; };
  std::map<unsigned, Driver> drivers;
  std::set<unsigned> ambiguous;
  top.walk([&](Operation *op) {
    if (!isa<ConnectOp, StrictConnectOp>(op)) return;
    auto dest = dyn_cast<BlockArgument>(op->getOperand(0));
    if (!dest || dest.getOwner() != top.getBodyBlock() ||
        top.getPortDirection(dest.getArgNumber()) != Direction::Out) return;
    unsigned index = dest.getArgNumber();
    auto source = dyn_cast<BlockArgument>(op->getOperand(1));
    if (op->getBlock() != top.getBodyBlock() || !source ||
        source.getOwner() != top.getBodyBlock() ||
        top.getPortDirection(source.getArgNumber()) != Direction::In ||
        source.getType() != dest.getType()) {
      ambiguous.insert(index);
      return;
    }
    if (!drivers.emplace(index, Driver{source.getArgNumber(), op}).second)
      ambiguous.insert(index);
  });
  std::map<unsigned, unsigned> inputChannels;
  std::set<unsigned> repeatedInputs;
  for (unsigned i = 0; i < channels.size(); ++i)
    if (!channels[i].source)
      for (unsigned port : channels[i].ports)
        if (!inputChannels.emplace(port, i).second) repeatedInputs.insert(port);
  SmallVector<std::pair<unsigned, unsigned>> pairs;
  std::set<unsigned> usedChannels, usedPorts;
  for (unsigned i = 0; i < channels.size(); ++i) {
    auto &source = channels[i];
    if (!source.source) continue;
    unsigned direct = 0;
    for (unsigned port : source.ports) direct += drivers.count(port);
    if (!direct) continue;
    if (direct != source.ports.size()) return reject("has an incomplete direct source group");
    std::optional<unsigned> sinkIndex;
    std::set<unsigned> inputs;
    for (unsigned port : source.ports) {
      if (ambiguous.count(port)) return reject("has ambiguous or conditional payload drivers");
      const auto &driver = drivers.at(port);
      auto found = inputChannels.find(driver.input);
      if (found == inputChannels.end() || repeatedInputs.count(driver.input))
        return reject("input must belong to one complete channel");
      if (sinkIndex && *sinkIndex != found->second)
        return reject("source combines separate input tokens");
      sinkIndex = found->second;
      if (!inputs.insert(driver.input).second)
        return reject("source repeats an input payload field");
      // Excision must fork bridge tokens before this step. Sharing a raw input
      // with a model or another source would require a distinct token consumer.
      for (auto &use : top.getBodyBlock()->getArgument(driver.input).getUses())
        if (use.getOwner() != driver.connect || use.getOperandNumber() != 1)
          return reject("input still has an unexcised fanout or non-channel use");
    }
    const auto &sink = channels[*sinkIndex];
    if (inputs != std::set<unsigned>(sink.ports.begin(), sink.ports.end()))
      return reject("source does not cover the complete input token");
    if (!usedChannels.insert(i).second || !usedChannels.insert(*sinkIndex).second)
      return reject("channel participates in multiple direct paths");
    for (unsigned port : source.ports)
      if (!usedPorts.insert(port).second) return reject("output has duplicate channel identities");
    for (unsigned port : sink.ports)
      if (!usedPorts.insert(port).second) return reject("input has duplicate channel identities");
    pairs.emplace_back(i, *sinkIndex);
  }
  if (pairs.empty()) return success();

  std::set<std::string> names;
  for (const auto &port : top.getPorts()) names.insert(port.name.str());
  for (auto instance : top.getOps<InstanceOp>()) names.insert(instance.getName().str());
  std::map<std::string, std::string> renames;
  std::string prefix = "~" + circuit.getName().str() + "|" + top.getName().str() + ">";
  // Plan every type, name, identity and protection before changing any ports.
  for (unsigned index : usedChannels) {
    auto &channel = channels[index];
    channel.newName = channel.name + (channel.source ? "_source" : "_sink");
    if (!names.insert(channel.newName).second) return reject("port name already exists: " + channel.newName);
    SmallVector<BundleType::BundleElement> elements;
    std::set<std::string> fields;
    for (unsigned port : channel.ports) {
      auto type = dyn_cast<FIRRTLBaseType>(top.getPortType(port));
      if (!isPayloadType(type)) return reject("payload is not a passive integer or aggregate");
      std::string field;
      if (channel.ports.size() > 1) {
        StringRef a = top.getPortName(port), b = channel.name;
        while (!a.empty() && !b.empty() && a.front() == b.front()) {
          a = a.drop_front(); b = b.drop_front();
        }
        field = a.str();
        if (field.empty() || !fields.insert(field).second)
          return reject("multiport payload has empty or duplicate field names");
        elements.push_back({StringAttr::get(ctx, field), false, type});
      }
      channel.fields.push_back(field);
      std::string replacement = prefix + channel.newName + ".bits" +
          (field.empty() ? "" : "." + field);
      renames.emplace(prefix + top.getPortName(port).str(), replacement);
    }
    FIRRTLBaseType payload = channel.ports.size() == 1
        ? cast<FIRRTLBaseType>(top.getPortType(channel.ports.front()))
        : FIRRTLBaseType(BundleType::get(ctx, elements));
    channel.type = BundleType::get(ctx, {
        {StringAttr::get(ctx, "ready"), true, bit},
        {StringAttr::get(ctx, "valid"), false, bit},
        {StringAttr::get(ctx, "bits"), false, payload}});
    channel.info = PortInfo(StringAttr::get(ctx, channel.newName), channel.type,
                            channel.source ? Direction::Out : Direction::In);
    SmallVector<Annotation> protections;
    SmallVector<circt::hw::InnerSymPropertiesAttr> symbols;
    std::set<std::string> symbolNames;
    std::set<unsigned> symbolFields;
    for (auto [i, port] : llvm::enumerate(channel.ports)) {
      unsigned offset = channel.type.getFieldID(2);
      if (channel.ports.size() > 1) offset += cast<BundleType>(payload).getFieldID(i);
      auto fieldType = dyn_cast<circt::hw::FieldIDTypeInterface>(top.getPortType(port));
      uint64_t maximum = fieldType ? fieldType.getMaxFieldID() : 0;
      if (auto sym = top.getPortSymbolAttr(port))
        for (auto property : sym) {
          unsigned oldID = property.getFieldID();
          if (oldID > maximum || !symbolNames.insert(property.getName().getValue().str()).second ||
              !symbolFields.insert(offset + oldID).second)
            return reject("port symbol has an invalid or repeated payload identity");
          symbols.push_back(circt::hw::InnerSymPropertiesAttr::get(
              ctx, property.getName(), offset + oldID, property.getSymVisibility()));
        }
      for (auto annotation : AnnotationSet::forPort(top, port)) {
        auto rawID = annotation.getDict().get("circt.fieldID");
        auto id = dyn_cast_or_null<IntegerAttr>(rawID);
        if (!annotation.isClass(AnnotationClasses::DontTouch) ||
            annotation.getDict().get("target") ||
            (rawID && (!id || id.getValue().isNegative() || id.getValue().getActiveBits() > 32 ||
                       id.getValue().getZExtValue() > maximum)))
          return reject("port annotation requires a payload transfer policy");
        protections.emplace_back(annotation, offset + (id ? id.getValue().getZExtValue() : 0));
      }
    }
    channel.info->annotations = AnnotationSet(protections, ctx);
    if (!symbols.empty()) {
      llvm::sort(symbols, [](auto a, auto b) { return a.getFieldID() < b.getFieldID(); });
      channel.info->sym = circt::hw::InnerSymAttr::get(ctx, symbols);
    }
  }
  SmallVector<Attribute> annotations;
  for (Attribute attr : raw)
    annotations.push_back(mapRetainedAnnotationTargets(attr, [&](StringAttr spelling) {
      for (const auto &[before, after] : renames) {
        StringRef value = spelling.getValue();
        if (value == before || (value.starts_with(before) && value.size() > before.size() &&
            (value[before.size()] == '.' || value[before.size()] == '[')))
          return StringAttr::get(ctx, after + value.drop_front(before.size()).str());
      }
      return spelling;
    }));

  SmallVector<unsigned> order;
  for (bool source : {false, true})
    for (unsigned index : usedChannels)
      if (channels[index].source == source) order.push_back(index);
  OpBuilder builder(top.getBodyBlock(), top.getBodyBlock()->begin());
  for (unsigned index : order) {
    auto &channel = channels[index];
    unsigned port = top.getNumPorts();
    top.insertPorts({{port, *channel.info}});
    channel.value = top.getBodyBlock()->getArgument(port);
    Value bits = builder.create<SubfieldOp>(top.getLoc(), channel.value, "bits");
    for (auto [i, oldPort] : llvm::enumerate(channel.ports)) {
      Value leaf = channel.fields[i].empty() ? bits :
          Value(builder.create<SubfieldOp>(top.getLoc(), bits, channel.fields[i]));
      top.getBodyBlock()->getArgument(oldPort).replaceAllUsesWith(leaf);
    }
  }
  for (auto [source, sink] : pairs) {
    Value out = channels[source].value, in = channels[sink].value;
    Value outValid = builder.create<SubfieldOp>(top.getLoc(), out, "valid");
    Value inValid = builder.create<SubfieldOp>(top.getLoc(), in, "valid");
    Value outReady = builder.create<SubfieldOp>(top.getLoc(), out, "ready");
    Value inReady = builder.create<SubfieldOp>(top.getLoc(), in, "ready");
    builder.create<ConnectOp>(top.getLoc(), outValid, inValid);
    builder.create<ConnectOp>(top.getLoc(), inReady, outReady);
  }
  llvm::BitVector erase(top.getNumPorts());
  for (unsigned port : usedPorts) erase.set(port);
  top.erasePorts(erase);
  circuit->setAttr("rawAnnotations", ArrayAttr::get(ctx, annotations));
  converted = pairs.size();
  return success();
}
