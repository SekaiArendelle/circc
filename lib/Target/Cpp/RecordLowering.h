#ifndef CIRCC_LIB_TARGET_CPP_RECORDLOWERING_H
#define CIRCC_LIB_TARGET_CPP_RECORDLOWERING_H

#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/Support/LogicalResult.h"

#include <cstdint>
#include <string>

namespace cir {
class StructType;
} // namespace cir

namespace circc::detail {

/// Encode the full CIR record kind and name as lowercase hexadecimal bytes
/// after "circc_record_". This names internal record types; it is not C++
/// template or function mangling. Anonymous records return an empty name and
/// are rejected by lowerRecordDeclarations. Names are stable across calls and
/// do not depend on discovery order; collisions are diagnosed, never renamed.
std::string getRecordTypeName(cir::StructType type);

/// Name a field by its CIR storage index, independently of source spelling.
std::string getRecordFieldName(unsigned index);

/// Conventional scalar/pointer alignment in bytes for the existing 64-bit
/// target contract; supported records use their strictest field alignment.
/// Return zero for unsupported scalar or record storage. Module-specific ABI
/// metadata is checked separately by lowerRecordDeclarations.
uint64_t naturalAlignment(mlir::Type type);

/// Accept supported scalars, default-address-space pointers, and complete,
/// named, nonempty records with scalar/pointer fields. Pointer cycles
/// terminate; void and named incomplete records are allowed only as pointees.
/// Nested records by value, unions, arrays, and packed/padded or ABI-converted
/// records are rejected. This type-only predicate does not validate module ABI
/// metadata or operations.
bool isSupportedStorageType(mlir::Type type);

/// Discover records in all operation/region types and attributes, including
/// function signatures and allocation type attributes. Validate the bounded
/// storage subset, ABI metadata, and generated names before emitting anything.
/// Complete records become native EmitC struct/field operations; incomplete
/// records get forward declarations and must only be used through pointers.
/// The pinned EmitC has no native struct forward declaration, so only those
/// declarations use VerbatimOp. No methods or access specifiers are emitted.
///
/// The caller must insert at file scope before all globals and functions, and
/// must call this once before converting record uses. Source IR is not
/// modified.
mlir::LogicalResult lowerRecordDeclarations(mlir::ModuleOp sourceModule,
                                            mlir::OpBuilder &builder);

} // namespace circc::detail

#endif // CIRCC_LIB_TARGET_CPP_RECORDLOWERING_H
