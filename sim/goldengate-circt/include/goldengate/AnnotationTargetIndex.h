// See LICENSE for license details.
#pragma once

#include "goldengate/TargetUtils.h"
#include <memory>

namespace goldengate {
// Resolve many local targets while the circuit's modules and port signatures
// are unchanged. Destroy this index before mutating IR; rebuild after each
// channel rewrite. No resolved SSA values or port indices survive that scope.
// Parsing, aggregate field selection and errors match resolveAnnotationTarget.
class AnnotationTargetIndex {
public:
  explicit AnnotationTargetIndex(circt::firrtl::CircuitOp circuit);
  ~AnnotationTargetIndex();
  AnnotationTargetIndex(const AnnotationTargetIndex &) = delete;
  AnnotationTargetIndex &operator=(const AnnotationTargetIndex &) = delete;

  std::optional<GGTarget> resolve(llvm::StringRef spelling, std::string &error);

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};
} // namespace goldengate
