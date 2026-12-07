#ifndef CIRCC_TARGET_CPP_CIRTOCPP_H
#define CIRCC_TARGET_CPP_CIRTOCPP_H

#include "clang/Basic/LangStandard.h"

#include "mlir/IR/BuiltinOps.h"
#include "mlir/Support/LogicalResult.h"

#include "llvm/Support/raw_ostream.h"

namespace circc {

// Translate a borrowed, verified CIR module. Preparation operates on a clone;
// sourceModule remains unchanged on both success and failure. Its context must
// outlive the translation. The output is source, without an ABI preservation
// guarantee across targets or language linkage modes.
mlir::LogicalResult translateToCpp(mlir::ModuleOp sourceModule,
                                   llvm::raw_ostream &output,
                                   clang::LangStandard::Kind standard);

} // namespace circc

#endif // CIRCC_TARGET_CPP_CIRTOCPP_H
