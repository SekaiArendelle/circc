#include "CppLowering.h"
#include "RecordLowering.h"

#include "clang/CIR/Dialect/IR/CIRDialect.h"

#include "mlir/Dialect/EmitC/IR/EmitC.h"

#include "llvm/ADT/STLExtras.h"

namespace circc::detail {
namespace {

mlir::FailureOr<mlir::Type> convertTypeImpl(mlir::Type type,
                                            mlir::Operation *context,
                                            mlir::OpBuilder &builder,
                                            bool allowIncomplete) {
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
  if (auto record = mlir::dyn_cast<cir::StructType>(type)) {
    std::string name = getRecordTypeName(record);
    if (name.empty()) {
      context->emitError("anonymous records are not yet supported");
      return mlir::failure();
    }
    if (record.isIncomplete() && !allowIncomplete) {
      context->emitError("incomplete record values are not yet supported");
      return mlir::failure();
    }
    if (record.isComplete() && !isSupportedStorageType(record)) {
      context->emitError("unsupported CIR record storage type: ") << record;
      return mlir::failure();
    }
    // Stop type conversion at the record boundary. Elaborated names work in C
    // without a typedef, including pointers to recursive/incomplete records.
    return mlir::emitc::OpaqueType::get(builder.getContext(), "struct " + name);
  }
  if (auto pointer = mlir::dyn_cast<cir::PointerType>(type)) {
    if (pointer.getAddrSpace()) {
      context->emitError("non-default pointer address spaces are not "
                         "supported");
      return mlir::failure();
    }
    if (mlir::isa<cir::VoidType>(pointer.getPointee()))
      return mlir::emitc::PointerType::get(
          mlir::emitc::OpaqueType::get(builder.getContext(), "void"));
    auto pointee = convertTypeImpl(pointer.getPointee(), context, builder,
                                   /*allowIncomplete=*/true);
    if (mlir::failed(pointee))
      return mlir::failure();
    return mlir::emitc::PointerType::get(*pointee);
  }
  context->emitError("unsupported CIR type for C++ translation: ") << type;
  return mlir::failure();
}

} // namespace

mlir::FailureOr<mlir::Type> convertType(mlir::Type type,
                                        mlir::Operation *context,
                                        mlir::OpBuilder &builder) {
  return convertTypeImpl(type, context, builder, /*allowIncomplete=*/false);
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
