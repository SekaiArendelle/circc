#ifndef CIRCC_LIB_TARGET_CPP_ARRAYLOWERING_H
#define CIRCC_LIB_TARGET_CPP_ARRAYLOWERING_H

#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/Support/LogicalResult.h"

#include "llvm/ADT/DenseMap.h"

#include <optional>

namespace cir {
class GlobalOp;
} // namespace cir

namespace circc::detail {

/// Accept only positive fixed rank-one arrays of fundamental 8/16/32/64-bit
/// integers, bool, float, or double, with extent and byte size in int64_t.
/// This storage-only predicate must not be used for scalar values, pointer
/// pointees, record fields, or function/block argument types.
bool isSupportedArrayStorageType(mlir::Type type);

/// Convert an array object type to native EmitC ArrayType after checking the
/// element layout. Never call general convertType on an array storage address;
/// it intentionally continues to reject array values and pointers to arrays.
mlir::FailureOr<mlir::Type> convertArrayStorageType(mlir::Type type,
                                                    mlir::Operation *context,
                                                    mlir::OpBuilder &builder);

/// Convert only a matching #cir.zero global array initializer to {0}. This
/// attribute is valid only in a global initializer, never a scalar LiteralOp.
mlir::FailureOr<mlir::Attribute>
convertArrayGlobalInitializer(cir::GlobalOp global, mlir::OpBuilder &builder);

/// Validate storage-only array uses before native storage operations can be
/// created. On the caller's owned clone, replace checked GetElementOp with CIR
/// array_to_ptrdecay plus PtrStrideOp. Discard the clone on failure. Run before
/// preparation preflight/hoisting; sourceModule borrowed by the public API must
/// never be passed here.
mlir::LogicalResult prepareArrays(mlir::ModuleOp preparedModule);

/// Recognize array allocas, array global addresses, and array_to_ptrdecay.
/// Unlike scalar addresses, an array storage address maps to a native ArrayType
/// object token in values, never to LValueType<ArrayType>,
/// PointerType<ArrayType>, or an entry in addressedObjects. Validate all its
/// users before creating that token; only checked decay/GetElement are allowed
/// (GetElement is normalized by prepareArrays). Scalar element pointers use the
/// ordinary lowering.
std::optional<mlir::LogicalResult>
lowerArrayOperation(mlir::Operation &operation, mlir::OpBuilder &builder,
                    llvm::DenseMap<mlir::Value, mlir::Value> &values);

} // namespace circc::detail

#endif // CIRCC_LIB_TARGET_CPP_ARRAYLOWERING_H
