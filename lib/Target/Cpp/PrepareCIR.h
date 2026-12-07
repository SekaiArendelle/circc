#ifndef CIRCC_TARGET_CPP_PREPARECIR_H
#define CIRCC_TARGET_CPP_PREPARECIR_H

#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/OwningOpRef.h"
#include "mlir/Support/LogicalResult.h"

namespace circc {

/// Clone sourceModule, normalize supported constructor aliases and reference
/// parameter slots, and flatten supported CIR scopes, conditionals, loops, and
/// ordinary switches for C/C++ lowering. The caller owns the returned module;
/// sourceModule is never modified, including on failure. Both modules share
/// their MLIRContext, which must outlive the returned owner.
///
/// Only functions containing supported structured operations run the hoisting
/// and flattening passes. Unsupported region operations and alloca qualifiers
/// are rejected before either pass runs. Other leaf operations still need the
/// usual validation by the C/C++ lowering.
///
/// Switches accept fundamental 8/16/32/64-bit integer selectors and direct
/// equal/anyof/default cases. Case regions may have multiple blocks. Flat
/// switches in every function expand to equality branches, preserving the
/// selector's single evaluation and all successor operands.
mlir::FailureOr<mlir::OwningOpRef<mlir::ModuleOp>>
prepareCIR(mlir::ModuleOp sourceModule);

} // namespace circc

#endif // CIRCC_TARGET_CPP_PREPARECIR_H
