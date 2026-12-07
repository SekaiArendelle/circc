#ifndef CIRCC_TARGET_CPP_PREPAREOBJECTS_H
#define CIRCC_TARGET_CPP_PREPAREOBJECTS_H

#include "mlir/IR/BuiltinOps.h"
#include "mlir/Support/LogicalResult.h"

namespace circc::detail {

/// Prepare narrowly supported reference-parameter slots and custom constructor
/// aliases in verified CIR. preparedModule must be the caller's owned clone;
/// this function mutates it and may leave partial changes on failure. Call
/// immediately before constant-alloca folding and preparation preflight. The
/// caller must discard the clone on failure to preserve the borrowed input.
///
/// Unproven slots remain for preflight to reject. Unsupported aliases fail
/// explicitly; ordinary nonalias functions still require the usual lowering
/// validation. Record layout and source-language semantics require separate
/// validation by record lowering.
mlir::LogicalResult prepareObjects(mlir::ModuleOp preparedModule);

} // namespace circc::detail

#endif // CIRCC_TARGET_CPP_PREPAREOBJECTS_H
