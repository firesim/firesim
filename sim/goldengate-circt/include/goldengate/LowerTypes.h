// See LICENSE for license details.
#pragma once

#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include "mlir/IR/BuiltinOps.h"
#include <string>

namespace goldengate {
enum class RetainedTargetScope { All, FpgaDebugOnly };
// Resolve legacy Chisel BoringUtils SourceAnnotation/SinkAnnotation nets using
// CIRCT's annotation lowering, with ordinary ports rather than reference ports.
// Only these two raw classes are replayed; every other raw/attached annotation
// is preserved. Run before aggregate lowering and initialization checks.
// Failure preserves the original circuit. Success can add hierarchy ports and
// connections, invalidating structural analyses. An absent wiring net is a no-op.
mlir::LogicalResult lowerSourceSinkWiring(
    mlir::ModuleOp module, circt::firrtl::CircuitOp circuit, std::string &error);
// Requires: imported FIRRTL with rawAnnotations and resolvable local selectors.
// Consumes: DontTouch/host/global reset signal/FPGA debug references to empty
// aggregates and zero-width leaves; temporary leaf identities and identical
// expanded signal/debug annotations.
// Produces: ground DontTouch/FAME host clock/reset and HostClockSource/Sink
// targets; public/internal FPGA debug ComponentName leaves (preserving legacy
// JSON spelling when supplied); public/internal GlobalResetCondition source
// and sink leaves (the wiring consumer enforces one source); exact
// AutoCounter/trigger event, clock and
// optional reset references for public and internal classes; exact FAME channel
// clock/source/sink
// references in original order, including
// DecoupledForwardChannel optional nested ready/valid references, and exact
// FAMEChannelPortsAnnotation optional clockPort and ordered ports references.
// SRAM ModelReadPort/ModelWritePort/ModelReadWritePort data, mask, address,
// enable and mode members each transfer to exactly one ground identity.
// Exact zero-width references reject, matching SFC RTRenamer after RemoveZeroWidth.
// Fanout annotations omit zero-width leaves, including widths inferred as zero.
// Mutates: resolves CHIRRTL, infers widths/resets, lowers aggregates, uniquifies
// declaration names, synchronizes instance ports, and transfers retained targets.
// Instance prefixes follow SFC DestructTypes namespace rules, including
// intermediate aggregate-name collisions. Schema target members follow exact
// local/hierarchical instance tokens; unrelated payload text and native inner
// symbols remain unchanged.
// Requires analyses: FIRRTL subtype/field IDs and CIRCT inner symbol namespaces.
// Preserves: annotation payload/order, unrelated annotations, native leaf symbols
// and InnerRefs. Structural analyses must be rebuilt after lowering.
// Outputs: ground retained selectors, unique names, matching module/instance
// interfaces, and no temporary identities. AutoCounter/trigger selectors each
// name one ground value; their consumers check missing clock/reset metadata.
// Unresolved ground trigger/global reset references remain for unused-annotation
// cleanup when one side of the wiring is absent.
// Native aggregate inner symbols remain subject to CIRCT LowerTypes validation.
// FpgaDebugOnly is for late AutoILA lowering after FAME channel consumption:
// transfer debug selections only and preserve the other raw records verbatim,
// including historical channel endpoints whose ports have already been removed.
mlir::LogicalResult lowerTypesWithRetainedTargets(
    mlir::ModuleOp module, circt::firrtl::CircuitOp circuit,
    std::string &error, RetainedTargetScope scope = RetainedTargetScope::All);
// Requires: imported target FIRRTL and retained annotations. Legacy wiring may
// supply drivers for initially unconnected BoringUtils sinks.
// Runs source/sink wiring, ground-target transfer, DropConst and ExpandWhens, matching
// the Scala LowForm input to FAME. Conditional/last-connect drivers become
// explicit muxes before FAME hierarchy and data dependencies are analyzed.
// Consumes/produces annotations as above; ExpandWhens adds no GG annotations.
// Mutates: FIRRTL types, conditional regions and connections. Preserves named
// target identities/metadata; structural analyses must be rebuilt. No GG
// analyses required. Output: ground ports, no whens, one final driver per field.
mlir::LogicalResult normalizeFAMEInput(
    mlir::ModuleOp module, circt::firrtl::CircuitOp circuit, std::string &error);
} // namespace goldengate
