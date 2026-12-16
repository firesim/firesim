// See LICENSE for license details.
#pragma once
#include "circt/Dialect/FIRRTL/FIRRTLOps.h"
#include <string>
namespace goldengate::detail {
// Internal input for bridge ABI validators. The FPGA entry point constructs
// this only after validating complete allocation and actual live routes. It
// replaces legacy dispatcher discovery, never bank/constructor validation.
struct AllocatedWidgetHeaderControl {
  mlir::ArrayAttr regions, bindings;
  unsigned addressBits;
  std::string memoryInterface;
  mlir::DictionaryAttr binding(llvm::StringRef port) const {
    mlir::DictionaryAttr result;
    for(auto attr:bindings) {
      auto row=mlir::dyn_cast<mlir::DictionaryAttr>(attr);
      if(row && row.getAs<mlir::StringAttr>("port")==port) {
        if(result)return {};result=row;
      }
    }
    return result;
  }
};
mlir::LogicalResult prepareAllocatedSimulationMasterHeader(circt::firrtl::CircuitOp circuit,
    const AllocatedWidgetHeaderControl &control, std::string &error);
mlir::LogicalResult prepareAllocatedClockBridgeHeader(circt::firrtl::CircuitOp circuit,
    const AllocatedWidgetHeaderControl &control, std::string &error);
mlir::LogicalResult prepareAllocatedResetPulseHeader(circt::firrtl::CircuitOp circuit,
    const AllocatedWidgetHeaderControl &control, std::string &error);
mlir::LogicalResult prepareAllocatedUARTHeader(circt::firrtl::CircuitOp circuit,
    const AllocatedWidgetHeaderControl &control, std::string &error);
mlir::LogicalResult prepareAllocatedPeekPokeHeader(circt::firrtl::CircuitOp circuit,
    const AllocatedWidgetHeaderControl &control, std::string &error);
mlir::LogicalResult prepareAllocatedBlockDevHeader(circt::firrtl::CircuitOp circuit,
    const AllocatedWidgetHeaderControl &control, std::string &error);
mlir::LogicalResult prepareAllocatedLoadMemHeader(circt::firrtl::CircuitOp circuit,
    const AllocatedWidgetHeaderControl &control, std::string &error);
mlir::LogicalResult prepareAllocatedTSIHeader(circt::firrtl::CircuitOp circuit,
    const AllocatedWidgetHeaderControl &control, std::string &error);
mlir::LogicalResult prepareAllocatedDMIHeader(circt::firrtl::CircuitOp circuit,
    const AllocatedWidgetHeaderControl &control, std::string &error);
mlir::LogicalResult prepareAllocatedFASEDHeader(circt::firrtl::CircuitOp circuit,
    const AllocatedWidgetHeaderControl &control, std::string &error);
} // namespace goldengate::detail
