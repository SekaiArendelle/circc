#ifndef CIRCC_LIB_TARGET_CPP_CPPLOWERING_H
#define CIRCC_LIB_TARGET_CPP_CPPLOWERING_H

#include "mlir/IR/Builders.h"
#include "mlir/Support/LogicalResult.h"

#include "llvm/ADT/DenseMap.h"

#include <optional>

namespace circc::detail {

mlir::FailureOr<mlir::Type> convertType(mlir::Type type,
                                        mlir::Operation *context,
                                        mlir::OpBuilder &builder);

// Diagnose an unmapped operand instead of retaining a value from the source IR.
mlir::FailureOr<mlir::Value>
lookup(mlir::Value value, mlir::Operation *context,
       const llvm::DenseMap<mlir::Value, mlir::Value> &values);

// An empty optional means the operation is not a recognized scalar operation.
std::optional<mlir::LogicalResult>
lowerScalarOperation(mlir::Operation &operation, mlir::OpBuilder &builder,
                     llvm::DenseMap<mlir::Value, mlir::Value> &values);

// An empty optional means the operation is not a recognized record operation.
std::optional<mlir::LogicalResult>
lowerRecordOperation(mlir::Operation &operation, mlir::OpBuilder &builder,
                     llvm::DenseMap<mlir::Value, mlir::Value> &values);

} // namespace circc::detail

#endif // CIRCC_LIB_TARGET_CPP_CPPLOWERING_H
