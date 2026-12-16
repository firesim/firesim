// See LICENSE for license details.
#pragma once
#include "llvm/ADT/StringRef.h"
namespace goldengate {
// These annotation fields contain user/source text or channel identities.
// A string resembling a FIRRTL target in one of them is still literal data.
inline bool isRetainedAnnotationLiteral(llvm::StringRef name) {
  return name == "widgetConstructorKey" || name == "clockInfo" ||
      name == "channelMapping" || name == "globalName" || name == "localName" ||
      name == "channelName" || name == "body" || name == "format" || name == "name";
}
} // namespace goldengate
