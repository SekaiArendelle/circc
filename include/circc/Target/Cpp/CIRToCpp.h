#ifndef CIRCC_TARGET_CPP_CIRTOCPP_H
#define CIRCC_TARGET_CPP_CIRTOCPP_H

#include "clang/Basic/LangStandard.h"

#include "mlir/IR/BuiltinOps.h"
#include "mlir/Support/LogicalResult.h"

#include "llvm/Support/raw_ostream.h"

namespace circc {

// Translate a borrowed, verified CIR module to C11, C17, C23, or C++11 through
// C++26, as selected by standard. The API name is historical; C output is also
// supported. Preparation operates on a clone; sourceModule remains unchanged
// on both success and failure. Its context must outlive the translation. The
// input must be self-contained: inherited data layouts are rejected. The
// output is source: the ABI and dynamic-linker binding policy are selected
// during recompilation rather than preserved by translation. Supported data
// pointer bitcasts transport address bits; memory accesses require live,
// compatible, naturally aligned objects. Endpoint checks do not validate
// provenance or aliasing. The flat integral 64-bit target contract requires
// recompilation to preserve data pointer address bits through uint64_t,
// including null and unused misaligned pointer conversions. Broader pointer
// reinterpretation/load models and pointer/integer casts remain unsupported.
mlir::LogicalResult translateToCpp(mlir::ModuleOp sourceModule,
                                   llvm::raw_ostream &output,
                                   clang::LangStandard::Kind standard);

} // namespace circc

#endif // CIRCC_TARGET_CPP_CIRTOCPP_H
