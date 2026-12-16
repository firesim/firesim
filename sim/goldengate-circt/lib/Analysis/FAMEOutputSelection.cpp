// See LICENSE for license details.
#include "goldengate/FAMEPortAnalysis.h"
#include "goldengate/AnnotationClasses.h"
#include <set>

using namespace circt::firrtl;

// A debug widget consumes tokens without supplying any model input. Waiting
// for every input on such a branch cannot create a token dependency cycle.
// Check every consumer of a shared producer, including its global aliases.
static bool isDebugSink(goldengate::PreparedFAMEAnalysis &prepared,
                        const std::string &name) {
  using namespace goldengate;
  auto channels = prepared.channels();
  auto channel = llvm::find_if(channels, [&](const auto &c) {
    return c.name == name;
  });
  if (channel == channels.end() || channel->kind != ChannelKind::Pipe ||
      !channel->sinks.empty())
    return false;
  bool found = false;
  auto raw = prepared.circuit()->getAttrOfType<mlir::ArrayAttr>("rawAnnotations");
  for (auto attr : raw) {
    auto anno = mlir::dyn_cast<mlir::DictionaryAttr>(attr);
    if (!anno || anno.getAs<mlir::StringAttr>("class") != AnnotationClasses::BridgeIO)
      continue;
    auto mapping = anno.getAs<mlir::DictionaryAttr>("channelMapping");
    if (!mapping)
      continue;
    for (auto entry : mapping) {
      auto global = mlir::dyn_cast<mlir::StringAttr>(entry.getValue());
      if (!global || global.getValue() != name)
        continue;
      auto widget = anno.getAs<mlir::StringAttr>("widgetClass");
      if (widget != AnnotationClasses::PrintBridgeModule &&
          widget != "midas.widgets.AssertBridgeModule")
        return false;
      found = true;
    }
  }
  return found;
}

std::optional<goldengate::FAMEDataSelection>
goldengate::analyzeFAMEDataSelection(CircuitOp circuit, FModuleOp model,
                                    std::string &error) {
  auto prepared = PreparedFAMEAnalysis::create(circuit, error);
  if (!prepared) return std::nullopt;
  return analyzeFAMEDataSelection(*prepared, model, error);
}

std::optional<goldengate::FAMEDataSelection>
goldengate::analyzeFAMEDataSelection(PreparedFAMEAnalysis &prepared,
                                    FModuleOp model, std::string &error) {
  const auto *hierarchy = &prepared.hierarchy();
  llvm::SmallVector<ModelChannelBinding> modelBindings;
  FAMEDataSelection selection;
  auto &outputs = selection.outputs;
  std::set<std::string> globalNames, localOutputs, localInputs;
  std::set<unsigned> boundPorts;
  llvm::SmallVector<const ModelPortGroup *> outputGroups;
  llvm::SmallVector<llvm::SmallVector<unsigned>> outputOrders;
  llvm::SmallVector<const ModelPortGroup *> inputGroups;
  llvm::SmallVector<llvm::SmallVector<unsigned>> inputOrders;
  llvm::SmallVector<llvm::SmallVector<InstanceOp>> inputInstances;
  for (auto [index, value] : llvm::enumerate(prepared.channels())) {
    const auto *channel = &value;
    if (!globalNames.insert(channel->name).second) {
      error = "duplicate global FAME channel: " + channel->name;
      return std::nullopt;
    }
    if (channel->kind == ChannelKind::TargetClock)
      continue;
    auto bindings = prepared.bindingsFor(index, error);
    if (!bindings)
      return std::nullopt;
    for (const auto &binding : *bindings) {
      auto boundModule = binding.portGroup->module;
      if (boundModule.getOperation() != model.getOperation())
        continue;
      if (binding.portGroup->direction == Direction::In) {
        llvm::SmallVector<unsigned> orderedPorts;
        for (const auto &sink : channel->sinks)
          if (sink.port && sink.module == hierarchy->top)
            for (const auto *connection : prepared.connectionsForTopPort(*sink.port))
              if (connection->instance == binding.instance)
                orderedPorts.push_back(connection->instancePort);
        auto previous = llvm::find(inputGroups, binding.portGroup);
        if (previous != inputGroups.end()) {
          unsigned index = previous - inputGroups.begin();
          if (orderedPorts != inputOrders[index] ||
              selection.inputs[index].fieldCount != channel->sinks.size() ||
              llvm::is_contained(inputInstances[index], binding.instance)) {
            error = "shared FAME input changes payload order or repeats an instance: " +
                    channel->name;
            return std::nullopt;
          }
          // SFC builds the local channel once per definition. Distinct
          // promoted instances retain separate global input connections.
          inputInstances[index].push_back(binding.instance);
          continue;
        }
        inputGroups.push_back(binding.portGroup);
        inputOrders.push_back(std::move(orderedPorts));
        inputInstances.push_back({binding.instance});
      }
      if (binding.portGroup->direction == Direction::Out) {
        // InferModelPorts has already deduplicated (clock, ordered ports).
        // Binding matches port sets, so check order again before sharing a
        // producer. Sorting here would silently accept reversed payloads.
        llvm::SmallVector<unsigned> orderedPorts;
        for (const auto &source : channel->sources)
          if (source.port && source.module == hierarchy->top)
            for (const auto *connection : prepared.connectionsForTopPort(*source.port))
              if (connection->instance == binding.instance)
                orderedPorts.push_back(connection->instancePort);
        auto previous = llvm::find(outputGroups, binding.portGroup);
        if (previous != outputGroups.end()) {
          unsigned index = previous - outputGroups.begin();
          auto &output = outputs[index];
          if (orderedPorts != outputOrders[index] ||
              output.fieldCount != channel->sources.size()) {
            error = "shared FAME output changes payload order: " +
                    channel->name;
            return std::nullopt;
          }
          // ModulePortDeduper keys on clock and ordered ports. Transport kind
          // stays on each global branch and does not create another FSM.
          output.globalAliases.push_back({channel->name, channel->kind});
          continue;
        }
        outputGroups.push_back(binding.portGroup);
        outputOrders.push_back(std::move(orderedPorts));
      }
      for (unsigned port : binding.instancePorts)
        if (!boundPorts.insert(port).second) {
          error = "two FAME channels claim model port: " +
                  model.getPortName(port).str();
          return std::nullopt;
        }
      modelBindings.push_back(binding);
      if (binding.portGroup->direction == Direction::In) {
        if (!localInputs.insert(binding.portGroup->name).second) {
          error = "duplicate local FAME input: " + binding.portGroup->name;
          return std::nullopt;
        }
        selection.inputs.push_back({channel->name, binding.portGroup->name,
                                    channel->kind,
                                    unsigned(channel->sinks.size())});
        continue;
      }
      if (!localOutputs.insert(binding.portGroup->name).second) {
        error = "duplicate local FAME output: " + binding.portGroup->name;
        return std::nullopt;
      }
      outputs.push_back({channel->name, binding.portGroup->name, channel->kind,
                         unsigned(channel->sources.size()), {}, {}});
    }
  }
  auto dependencies = analyzeLocalChannelDependencies(model, modelBindings);
  for (auto &output : outputs) {
    auto dependency = llvm::find_if(dependencies, [&](const auto &entry) {
      return entry.outputChannel == output.localName;
    });
    if (dependency == dependencies.end()) {
      error = "no dependencies for FAME output: " + output.localName;
      return std::nullopt;
    }
    if (dependency->onlyOpaqueSources &&
        isDebugSink(prepared, output.globalName) &&
        llvm::all_of(output.globalAliases, [&](const auto &alias) {
          return isDebugSink(prepared, alias.name);
        })) {
      // Never infer independence through an opaque source. Use the same
      // token set the model needs to advance, excluding the clock channel.
      output.dependency.outputChannel = output.localName;
      for (const auto &input : selection.inputs)
        output.dependency.inputChannels.push_back(input.localName);
      continue;
    }
    if (!dependency->unresolvedPorts.empty() ||
        !dependency->unresolvedCauses.empty()) {
      error = "FAME output " + output.localName +
              " has unresolved combinational dependencies:";
      for (const auto &port : dependency->unresolvedPorts)
        error += " port=" + port;
      for (const auto &cause : dependency->unresolvedCauses)
        error += " cause=" + cause;
      return std::nullopt;
    }
    output.dependency = *dependency;
  }
  return selection;
}

std::optional<llvm::SmallVector<goldengate::FAMEOutputSelection>>
goldengate::analyzeFAMEOutputSelection(CircuitOp circuit, FModuleOp model,
                                     std::string &error) {
  auto selection = analyzeFAMEDataSelection(circuit, model, error);
  if (!selection)
    return std::nullopt;
  return std::move(selection->outputs);
}
