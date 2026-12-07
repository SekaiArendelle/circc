#include "CppLowering.h"

#include "clang/CIR/Dialect/IR/CIRDialect.h"

#include "mlir/Dialect/EmitC/IR/EmitC.h"

#include "llvm/ADT/STLExtras.h"

namespace circc::detail {

mlir::FailureOr<mlir::Type> convertType(mlir::Type type,
                                        mlir::Operation *context,
                                        mlir::OpBuilder &builder) {
  if (auto integer = mlir::dyn_cast<cir::IntType>(type)) {
    if (integer.isBitInt() ||
        !llvm::is_contained({8U, 16U, 32U, 64U}, integer.getWidth())) {
      context->emitError("only fundamental 8-, 16-, 32-, and 64-bit CIR "
                         "integer types are supported");
      return mlir::failure();
    }
    mlir::IntegerType::SignednessSemantics signedness =
        integer.isSigned() ? mlir::IntegerType::SignednessSemantics::Signed
                           : mlir::IntegerType::SignednessSemantics::Unsigned;
    return mlir::IntegerType::get(builder.getContext(), integer.getWidth(),
                                  signedness);
  }
  if (mlir::isa<cir::BoolType>(type))
    return builder.getI1Type();
  if (mlir::isa<cir::SingleType>(type))
    return builder.getF32Type();
  if (mlir::isa<cir::DoubleType>(type))
    return builder.getF64Type();
  if (auto pointer = mlir::dyn_cast<cir::PointerType>(type)) {
    if (pointer.getAddrSpace()) {
      context->emitError("non-default pointer address spaces are not "
                         "supported");
      return mlir::failure();
    }
    auto pointee = convertType(pointer.getPointee(), context, builder);
    if (mlir::failed(pointee))
      return mlir::failure();
    return mlir::emitc::PointerType::get(*pointee);
  }
  context->emitError("unsupported CIR type for C++ translation: ") << type;
  return mlir::failure();
}

mlir::FailureOr<mlir::Value>
lookup(mlir::Value value, mlir::Operation *context,
       const llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  auto found = values.find(value);
  if (found == values.end()) {
    context->emitError("value is not produced by a supported CIR operation");
    return mlir::failure();
  }
  return found->second;
}

} // namespace circc::detail
