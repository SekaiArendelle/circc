#ifndef CIRCC_TARGET_CPP_PREPARECIR_H
#define CIRCC_TARGET_CPP_PREPARECIR_H

#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/OwningOpRef.h"
#include "mlir/Support/LogicalResult.h"

namespace circc {

/// Clone sourceModule, normalize supported constructor aliases, reference
/// parameter slots, fixed primitive-array initialization and addresses, and
/// narrowly checked immutable private byte-string storage identities,
/// then flatten supported CIR scopes, conditionals, loops, and ordinary
/// switches for C/C++ lowering. The caller owns the returned module;
/// sourceModule is never modified, including on failure. Both modules share
/// their MLIRContext, which must outlive the returned owner.
///
/// Only functions containing supported structured operations run the hoisting
/// and flattening passes. Unsupported region operations and alloca qualifiers
/// are rejected before either pass runs. Other leaf operations still need the
/// usual validation by the C/C++ lowering.
///
/// Fixed rank-one primitive arrays support mutable local storage, typed finite
/// constant-list or zero-initialized globals, and external declarations.
/// Fundamental s8/u8 StringAttr prefixes require exact storage/initializer and
/// prefix/element types, decoded byte counts and nonnegative exact zero
/// suffixes. Bytes become typed numeric values without transcoding or an
/// implicit NUL. Proven private backing-global initializer copies become typed
/// stores and compact zero-fill loops at the original copy location.
/// Initializer copy byte counts must fit uint32_t and unsigned; extents,
/// element bytes, and aligned wrapper sizes must fit positive signed 64 bits.
/// Storage uses natural alignment or represented alignment 16 for at least 16
/// element bytes. Element addresses normalize to decay and stride without
/// runtime bounds checks; runtime indices are 64-bit, with direct 8/16/32-bit
/// integer literals also accepted. Checked immutable private .str or canonical
/// .str.positive_decimal byte-array definitions remain distinct objects,
/// including empty/all-NUL zero storage. Only flat unflagged GetGlobal uses
/// with checked storage users are admitted; module/location metadata,
/// nested/unknown scopes and other symbol uses fail. Names are deterministic
/// circc_string_N internal storage identities, skipping every original source
/// symbol and planned name. Constant/private visibility and dso_local are
/// retained. This is not public or template symbol mangling. GlobalView
/// initializers and general literal-to-array copies remain outside this
/// normalization. Discard the owned clone after any failure.
///
/// Switches accept fundamental 8/16/32/64-bit integer selectors and direct
/// equal/anyof/default cases. Case regions may have multiple blocks. Flat
/// switches in every function expand to equality branches, preserving the
/// selector's single evaluation and all successor operands.
mlir::FailureOr<mlir::OwningOpRef<mlir::ModuleOp>>
prepareCIR(mlir::ModuleOp sourceModule);

} // namespace circc

#endif // CIRCC_TARGET_CPP_PREPARECIR_H
