#ifndef CIRCC_LIB_TARGET_CPP_ARRAYLOWERING_H
#define CIRCC_LIB_TARGET_CPP_ARRAYLOWERING_H

#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/Support/LogicalResult.h"

#include "llvm/ADT/DenseMap.h"

#include <optional>

namespace clang {
class LangOptions;
} // namespace clang

namespace cir {
class GetMemberOp;
class GlobalOp;
} // namespace cir

namespace circc::detail {

/// Accept only positive fixed rank-one arrays of fundamental 8/16/32/64-bit
/// integers, bool, float, or double, with extent and byte size in int64_t.
/// Used only for direct storage and the field-only record storage branch,
/// never general scalar values, pointer pointees, or function/block arguments.
bool isSupportedArrayStorageType(mlir::Type type);

/// Validate a direct default-space GetMember array origin, its exact admitted
/// complete record field, name/index properties only, and every storage user.
/// Only checked decay/GetElement may use it, even in unreachable code.
/// RecordOps alone lowers the origin to a tagged scalar first-element pointer.
/// Module ABI validation is still required before lowering any record
/// operation.
mlir::LogicalResult checkArrayMemberAddress(cir::GetMemberOp member);

/// Convert an array object type to native EmitC ArrayType after checking the
/// element layout. Never call general convertType on an array storage address;
/// it intentionally continues to reject array values and pointers to arrays.
mlir::FailureOr<mlir::Type> convertArrayStorageType(mlir::Type type,
                                                    mlir::Operation *context,
                                                    mlir::OpBuilder &builder);

/// Convert matching #cir.zero, an exactly typed finite primitive list, or a
/// checked fundamental s8/u8 byte string to a numeric brace initializer,
/// omitting an exact zero suffix. This attribute is valid only in a global
/// initializer, never a scalar LiteralOp.
mlir::FailureOr<mlir::Attribute>
convertArrayGlobalInitializer(cir::GlobalOp global, mlir::OpBuilder &builder);

/// Validate storage-only array uses before native storage operations can be
/// created. On the caller's owned clone, replace checked GetElementOp with CIR
/// array_to_ptrdecay plus PtrStrideOp. Discard the clone on failure. Run before
/// preparation preflight/hoisting. Also preflight and replace proven synthetic
/// backing-global initializer copies, in place, with scalar stores and bounded
/// zero-fill loops. Consume a backing symbol only if every enumerated use is
/// part of these chains. Independently plan and rename only checked immutable
/// private .str/.str.N byte-array definitions to internal storage identities;
/// retain each object and every checked decay/element address. Complete both
/// plans and array-use validation before mutating preparedModule. sourceModule
/// is borrowed read-only to reserve all original symbol names, including those
/// erased by earlier object preparation. It must never be used as the mutable
/// preparedModule argument.
mlir::LogicalResult prepareArrays(mlir::ModuleOp preparedModule,
                                  mlir::ModuleOp sourceModule);

/// Emit private native structs for align(16) local arrays. Each struct has one
/// aligned native ArrayType field, and its lvalue MemberOp result is the same
/// storage token used for naturally aligned A1 arrays. Run after record
/// declarations and before globals/functions. Source record admission and
/// general type conversion stay separate from this standalone wrapper path.
mlir::LogicalResult
lowerArrayStorageDeclarations(mlir::ModuleOp sourceModule,
                              mlir::OpBuilder &builder,
                              const clang::LangOptions &languageOptions);

/// Validate and emit the alignment prefix adjacent to the next array GlobalOp.
/// Call after all other global conversion succeeds, immediately before create.
mlir::LogicalResult
lowerArrayGlobalAlignment(cir::GlobalOp global, mlir::OpBuilder &builder,
                          const clang::LangOptions &languageOptions);

/// Recognize array allocas, array global addresses, and array_to_ptrdecay.
/// Direct Alloca/GetGlobal storage still maps to a native ArrayType object
/// token in values. A checked GetMember origin instead maps, only in RecordOps,
/// to an exact scalar first-element pointer; its checked defining op is the
/// tag. Decay forwards that pointer only for that exact member origin; all
/// other origins must still map to native ArrayType. Never create an array
/// LValue, pointer-to-array, or addressedObjects entry for either
/// representation. Validate every user first; only checked decay/GetElement are
/// allowed (GetElement is normalized by prepareArrays). Scalar element pointers
/// use ordinary lowering. Array dispatch leaves GetMember emission to
/// RecordOps.
std::optional<mlir::LogicalResult>
lowerArrayOperation(mlir::Operation &operation, mlir::OpBuilder &builder,
                    llvm::DenseMap<mlir::Value, mlir::Value> &values);

} // namespace circc::detail

#endif // CIRCC_LIB_TARGET_CPP_ARRAYLOWERING_H
