#include "CppLowering.h"
#include "RecordLowering.h"

#include "clang/CIR/Dialect/IR/CIRDialect.h"

#include "mlir/Dialect/EmitC/IR/EmitC.h"

#include "llvm/ADT/APFloat.h"
#include "llvm/ADT/APInt.h"

#include <algorithm>

namespace circc::detail {
namespace {

mlir::IntegerType scalarArithmeticType(mlir::IntegerType type) {
  // uint8_t/uint16_t otherwise promote to signed int (notably for multiply).
  return mlir::IntegerType::get(type.getContext(),
                                std::max(32U, type.getWidth()),
                                mlir::IntegerType::Unsigned);
}

mlir::Value scalarIntegerCast(mlir::OpBuilder &builder, mlir::Location location,
                              mlir::Type type, mlir::Value value) {
  if (value.getType() == type)
    return value;
  if (mlir::isa<mlir::emitc::PointerType>(value.getType()) &&
      value.getDefiningOp<mlir::emitc::LiteralOp>())
    // A pointer literal such as NULL may expand to nullptr in C23. Restore its
    // pointer type before the integer cast; nullptr_t cannot cast to integers.
    value =
        mlir::emitc::CastOp::create(builder, location, value.getType(), value,
                                    /*pure=*/true);
  return mlir::emitc::CastOp::create(builder, location, type, value,
                                     /*pure=*/true);
}

mlir::Value scalarIntegerConstant(mlir::OpBuilder &builder,
                                  mlir::Location location, mlir::Type type,
                                  int64_t value) {
  return mlir::emitc::ConstantOp::create(builder, location, type,
                                         builder.getIntegerAttr(type, value));
}

// Interpret the low N bits without out-of-range unsigned-to-signed casts,
// including in C++17. The conditional keeps both signed casts in range.
mlir::Value scalarIntegerResult(mlir::OpBuilder &builder,
                                mlir::Location location, mlir::IntegerType type,
                                mlir::Value value) {
  auto unsignedType = mlir::IntegerType::get(
      builder.getContext(), type.getWidth(), mlir::IntegerType::Unsigned);
  value = scalarIntegerCast(builder, location, unsignedType, value);
  if (type.isUnsigned())
    return value;

  auto expression = mlir::emitc::ExpressionOp::create(
      builder, location, type, mlir::ValueRange{value}, /*do_not_inline=*/true);
  mlir::OpBuilder::InsertionGuard guard(builder);
  builder.setInsertionPointToStart(&expression.createBody());
  mlir::Value bits = expression.getRegion().front().getArgument(0);
  auto maximum = scalarIntegerConstant(
      builder, location, unsignedType,
      llvm::APInt::getSignedMaxValue(type.getWidth()).getSExtValue());
  auto positive =
      mlir::emitc::CmpOp::create(builder, location, builder.getI1Type(),
                                 mlir::emitc::CmpPredicate::le, bits, maximum);
  auto positiveValue = scalarIntegerCast(builder, location, type, bits);
  auto complement =
      mlir::emitc::BitwiseNotOp::create(builder, location, unsignedType, bits);
  // Force truncation after ~: narrow unsigned operands undergo promotion.
  auto truncated = mlir::emitc::CastOp::create(builder, location, unsignedType,
                                               complement, /*pure=*/true);
  auto negativeValue = mlir::emitc::SubOp::create(
      builder, location, type,
      scalarIntegerConstant(builder, location, type, -1),
      scalarIntegerCast(builder, location, type, truncated));
  auto result = mlir::emitc::ConditionalOp::create(
      builder, location, type, positive, positiveValue, negativeValue);
  mlir::emitc::YieldOp::create(builder, location, result.getResult());
  return expression.getResult();
}

template <typename TargetOp>
mlir::LogicalResult
lowerScalarBinary(mlir::Operation &operation, mlir::OpBuilder &builder,
                  llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  auto type =
      convertType(operation.getResult(0).getType(), &operation, builder);
  auto lhs = lookup(operation.getOperand(0), &operation, values);
  auto rhs = lookup(operation.getOperand(1), &operation, values);
  if (mlir::failed(type) || mlir::failed(lhs) || mlir::failed(rhs))
    return mlir::failure();
  mlir::Location location = operation.getLoc();
  mlir::Value result;
  if (mlir::isa<cir::AddOp, cir::SubOp, cir::MulOp>(operation)) {
    auto integer = mlir::cast<mlir::IntegerType>(*type);
    auto arithmeticType = scalarArithmeticType(integer);
    // Unflagged signed arithmetic wraps. The same implementation refines the
    // poison results of nsw/nuw operations without introducing signed UB.
    mlir::Value left =
        scalarIntegerCast(builder, location, arithmeticType, *lhs);
    mlir::Value right =
        scalarIntegerCast(builder, location, arithmeticType, *rhs);
    result = TargetOp::create(builder, location, arithmeticType, left, right);
    result = scalarIntegerResult(builder, location, integer, result);
  } else {
    result = TargetOp::create(builder, location, *type, *lhs, *rhs);
  }
  values[operation.getResult(0)] = result;
  return mlir::success();
}

mlir::LogicalResult
lowerScalarUnary(mlir::Operation &operation, mlir::OpBuilder &builder,
                 llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  auto type =
      convertType(operation.getResult(0).getType(), &operation, builder);
  auto input = lookup(operation.getOperand(0), &operation, values);
  if (mlir::failed(type) || mlir::failed(input))
    return mlir::failure();
  mlir::Location location = operation.getLoc();
  mlir::Value result;
  if (mlir::isa<cir::FNegOp>(operation)) {
    result =
        mlir::emitc::UnaryMinusOp::create(builder, location, *type, *input);
  } else if (mlir::isa<cir::BoolType>(operation.getResult(0).getType())) {
    result =
        mlir::emitc::LogicalNotOp::create(builder, location, *type, *input);
  } else {
    auto integer = mlir::cast<mlir::IntegerType>(*type);
    auto arithmeticType = scalarArithmeticType(integer);
    mlir::Value operand =
        scalarIntegerCast(builder, location, arithmeticType, *input);
    if (mlir::isa<cir::IncOp>(operation))
      result = mlir::emitc::AddOp::create(
          builder, location, arithmeticType, operand,
          scalarIntegerConstant(builder, location, arithmeticType, 1));
    else if (mlir::isa<cir::DecOp>(operation))
      result = mlir::emitc::SubOp::create(
          builder, location, arithmeticType, operand,
          scalarIntegerConstant(builder, location, arithmeticType, 1));
    else if (mlir::isa<cir::MinusOp>(operation))
      result = mlir::emitc::UnaryMinusOp::create(builder, location,
                                                 arithmeticType, operand);
    else
      result = mlir::emitc::BitwiseNotOp::create(builder, location,
                                                 arithmeticType, operand);
    result = scalarIntegerResult(builder, location, integer, result);
  }
  values[operation.getResult(0)] = result;
  return mlir::success();
}

// Pointer arithmetic assumes that the source DLTI and target C ABI use flat,
// integral 64-bit default pointers and indices with natural scalar storage
// sizes. It supports scalar pointees and chains of pointers to those scalars;
// records and other aggregates need a separate layout contract.
mlir::FailureOr<uint64_t> scalarPointerElementSize(cir::PointerType pointer,
                                                   mlir::Operation *operation) {
  mlir::Type element = pointer.getPointee();
  bool pointerElement = mlir::isa<cir::PointerType>(element);
  while (auto nested = mlir::dyn_cast<cir::PointerType>(element))
    element = nested.getPointee();

  uint64_t size = 0;
  if (auto integer = mlir::dyn_cast<cir::IntType>(element);
      integer && integer.isFundamental())
    size = integer.getWidth() / 8;
  else if (mlir::isa<cir::BoolType>(element))
    size = 1;
  else if (mlir::isa<cir::SingleType>(element))
    size = 4;
  else if (mlir::isa<cir::DoubleType>(element))
    size = 8;
  else {
    operation->emitError(
        "pointer arithmetic supports only fundamental integer, "
        "bool, f32, f64, and scalar pointer-chain pointees");
    return mlir::failure();
  }
  return pointerElement ? 8 : size;
}

mlir::LogicalResult
lowerPointerStride(cir::PtrStrideOp stride, mlir::OpBuilder &builder,
                   llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  auto type = convertType(stride.getType(), stride, builder);
  auto countType = convertType(stride.getStride().getType(), stride, builder);
  if (mlir::failed(type) || mlir::failed(countType))
    return mlir::failure();
  auto size = scalarPointerElementSize(stride.getType(), stride);
  if (mlir::failed(size))
    return mlir::failure();

  auto integer = mlir::cast<cir::IntType>(stride.getStride().getType());
  // The pinned LLVM lowering treats narrow block arguments differently from
  // operation results and widens before negating some narrow operation results.
  // Only literal narrow counts have the straightforward CIR signedness rule.
  if (integer.getWidth() != 64 &&
      !stride.getStride().getDefiningOp<cir::ConstantOp>())
    return stride.emitError("pointer strides require 64-bit runtime counts or "
                            "narrow integer literals");

  auto base = lookup(stride.getBase(), stride, values);
  auto count = lookup(stride.getStride(), stride, values);
  if (mlir::failed(base) || mlir::failed(count))
    return mlir::failure();
  mlir::Location location = stride.getLoc();
  auto addressType = builder.getIntegerType(64, /*isSigned=*/false);
  mlir::Value address =
      scalarIntegerCast(builder, location, addressType, *base);
  // Signed counts convert modulo 2^64, sign-extending narrow literals first;
  // unsigned literals zero-extend. All scaling and addition then wrap unsigned.
  mlir::Value offset =
      scalarIntegerCast(builder, location, addressType, *count);
  if (*size != 1)
    offset = mlir::emitc::MulOp::create(
        builder, location, addressType, offset,
        scalarIntegerConstant(builder, location, addressType, *size));
  // CIR lowers to an unflagged GEP. Typed C/C++ pointer addition would instead
  // introduce immediate UB for unused out-of-allocation intermediate addresses.
  auto result = mlir::emitc::AddOp::create(builder, location, addressType,
                                           address, offset);
  values[stride.getResult()] = mlir::emitc::CastOp::create(
      builder, location, *type, result, /*pure=*/true);
  return mlir::success();
}

mlir::LogicalResult
lowerPointerDifference(cir::PtrDiffOp difference, mlir::OpBuilder &builder,
                       llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  auto pointerType =
      convertType(difference.getLhs().getType(), difference, builder);
  auto type = convertType(difference.getType(), difference, builder);
  if (mlir::failed(pointerType) || mlir::failed(type))
    return mlir::failure();
  auto integer = mlir::cast<cir::IntType>(difference.getType());
  if (!integer.isSigned() || integer.getWidth() != 64)
    return difference.emitError("pointer differences require a signed 64-bit "
                                "result");
  auto size =
      scalarPointerElementSize(difference.getLhs().getType(), difference);
  if (mlir::failed(size))
    return mlir::failure();
  auto lhs = lookup(difference.getLhs(), difference, values);
  auto rhs = lookup(difference.getRhs(), difference, values);
  if (mlir::failed(lhs) || mlir::failed(rhs))
    return mlir::failure();

  mlir::Location location = difference.getLoc();
  auto addressType = builder.getIntegerType(64, /*isSigned=*/false);
  mlir::Value left = scalarIntegerCast(builder, location, addressType, *lhs);
  mlir::Value right = scalarIntegerCast(builder, location, addressType, *rhs);
  auto bytes =
      mlir::emitc::SubOp::create(builder, location, addressType, left, right);
  auto resultType = mlir::cast<mlir::IntegerType>(*type);
  mlir::Value result =
      scalarIntegerResult(builder, location, resultType, bytes);
  if (*size != 1)
    // The positive signed divisor preserves negative differences without the
    // unsigned conversion induced by sizeof. Ordinary division also refines
    // LLVM's exact-division poison for an unused inexact difference.
    result = mlir::emitc::DivOp::create(
        builder, location, resultType, result,
        scalarIntegerConstant(builder, location, resultType, *size));
  values[difference.getResult()] = result;
  return mlir::success();
}

mlir::LogicalResult
lowerScalarComparison(cir::CmpOp comparison, mlir::OpBuilder &builder,
                      llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  auto type = convertType(comparison.getLhs().getType(), comparison, builder);
  auto lhs = lookup(comparison.getLhs(), comparison, values);
  auto rhs = lookup(comparison.getRhs(), comparison, values);
  if (mlir::failed(type) || mlir::failed(lhs) || mlir::failed(rhs))
    return mlir::failure();
  mlir::emitc::CmpPredicate predicate;
  switch (comparison.getKind()) {
  case cir::CmpOpKind::eq:
    predicate = mlir::emitc::CmpPredicate::eq;
    break;
  case cir::CmpOpKind::ne:
    predicate = mlir::emitc::CmpPredicate::ne;
    break;
  case cir::CmpOpKind::lt:
    predicate = mlir::emitc::CmpPredicate::lt;
    break;
  case cir::CmpOpKind::le:
    predicate = mlir::emitc::CmpPredicate::le;
    break;
  case cir::CmpOpKind::gt:
    predicate = mlir::emitc::CmpPredicate::gt;
    break;
  case cir::CmpOpKind::ge:
    predicate = mlir::emitc::CmpPredicate::ge;
    break;
  case cir::CmpOpKind::one:
  case cir::CmpOpKind::uno:
    return comparison.emitError("ordered/unordered floating comparisons are "
                                "not yet supported");
  }
  if (mlir::isa<cir::PointerType>(comparison.getLhs().getType()) &&
      comparison.getKind() != cir::CmpOpKind::eq &&
      comparison.getKind() != cir::CmpOpKind::ne)
    return comparison.emitError("ordered pointer comparisons are not yet "
                                "supported");
  values[comparison.getResult()] = mlir::emitc::CmpOp::create(
      builder, comparison.getLoc(), builder.getI1Type(), predicate, *lhs, *rhs);
  return mlir::success();
}

mlir::LogicalResult
lowerScalarShift(cir::ShiftOp shift, mlir::OpBuilder &builder,
                 llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  if (shift.getValue().getType() != shift.getType())
    return shift.emitError("scalar shift input and result types must match");
  auto type = convertType(shift.getType(), shift, builder);
  auto amountType = convertType(shift.getAmount().getType(), shift, builder);
  auto input = lookup(shift.getValue(), shift, values);
  auto amount = lookup(shift.getAmount(), shift, values);
  if (mlir::failed(type) || mlir::failed(amountType) || mlir::failed(input) ||
      mlir::failed(amount))
    return mlir::failure();
  auto integer = mlir::cast<mlir::IntegerType>(*type);
  auto arithmeticType = scalarArithmeticType(integer);
  auto countType = mlir::IntegerType::get(
      builder.getContext(), integer.getWidth(), mlir::IntegerType::Unsigned);
  mlir::Location location = shift.getLoc();
  // Match CIR's LLVM lowering, which truncates a wider count to the value's
  // width. Refine poison counts to a defined result rather than C++ shift UB.
  mlir::Value count = scalarIntegerCast(builder, location, countType, *amount);
  count = mlir::emitc::BitwiseAndOp::create(
      builder, location, countType, count,
      scalarIntegerConstant(builder, location, countType,
                            integer.getWidth() - 1));
  mlir::Value result;
  if (!shift.getIsShiftleft() && integer.isSigned()) {
    auto expression = mlir::emitc::ExpressionOp::create(
        builder, location, *type, mlir::ValueRange{*input, count},
        /*do_not_inline=*/true);
    mlir::OpBuilder::InsertionGuard guard(builder);
    builder.setInsertionPointToStart(&expression.createBody());
    mlir::Value value = expression.getRegion().front().getArgument(0);
    count = expression.getRegion().front().getArgument(1);
    auto negative = mlir::emitc::CmpOp::create(
        builder, location, builder.getI1Type(), mlir::emitc::CmpPredicate::lt,
        value, scalarIntegerConstant(builder, location, *type, 0));
    auto minusOne = scalarIntegerConstant(builder, location, *type, -1);
    // For negative x, ashr(x, n) = -1 - ((unsigned)(-1 - x) >> n).
    // Both subtractions and both selected signed casts are representable,
    // even for INT_MIN and n == 0. No signed >> is emitted in C++17.
    auto complement =
        mlir::emitc::SubOp::create(builder, location, *type, minusOne, value);
    auto magnitude = mlir::emitc::BitwiseRightShiftOp::create(
        builder, location, arithmeticType,
        scalarIntegerCast(builder, location, arithmeticType, complement),
        count);
    auto negativeValue = mlir::emitc::SubOp::create(
        builder, location, *type, minusOne,
        scalarIntegerCast(builder, location, *type, magnitude));
    auto positiveBits = mlir::emitc::BitwiseRightShiftOp::create(
        builder, location, arithmeticType,
        scalarIntegerCast(builder, location, arithmeticType, value), count);
    auto selected = mlir::emitc::ConditionalOp::create(
        builder, location, *type, negative, negativeValue,
        scalarIntegerCast(builder, location, *type, positiveBits));
    mlir::emitc::YieldOp::create(builder, location, selected.getResult());
    result = expression.getResult();
  } else {
    mlir::Value bits =
        scalarIntegerCast(builder, location, arithmeticType, *input);
    if (shift.getIsShiftleft())
      result = mlir::emitc::BitwiseLeftShiftOp::create(
          builder, location, arithmeticType, bits, count);
    else
      result = mlir::emitc::BitwiseRightShiftOp::create(
          builder, location, arithmeticType, bits, count);
    result = scalarIntegerResult(builder, location, integer, result);
  }
  values[shift.getResult()] = result;
  return mlir::success();
}

mlir::LogicalResult
lowerScalarCast(cir::CastOp cast, mlir::OpBuilder &builder,
                llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  auto sourceType = convertType(cast.getSrc().getType(), cast, builder);
  auto type = convertType(cast.getType(), cast, builder);
  auto input = lookup(cast.getSrc(), cast, values);
  if (mlir::failed(sourceType) || mlir::failed(type) || mlir::failed(input))
    return mlir::failure();
  switch (cast.getKind()) {
  case cir::CastKind::integral:
    values[cast.getResult()] = scalarIntegerResult(
        builder, cast.getLoc(), mlir::cast<mlir::IntegerType>(*type), *input);
    return mlir::success();
  case cir::CastKind::float_to_int: {
    auto floating = mlir::cast<mlir::FloatType>(*sourceType);
    auto integer = mlir::cast<mlir::IntegerType>(*type);
    unsigned width = integer.getWidth();
    llvm::APInt upperInteger = llvm::APInt::getOneBitSet(
        width + 2, integer.isSigned() ? width - 1 : width);
    llvm::APInt lowerInteger = integer.isSigned()
                                   ? -upperInteger - 1
                                   : llvm::APInt::getAllOnes(width + 2);
    llvm::APFloat lower(floating.getFloatSemantics());
    auto lowerStatus = lower.convertFromAPInt(lowerInteger, /*IsSigned=*/true,
                                              llvm::APFloat::rmTowardPositive);
    llvm::APFloat upper(floating.getFloatSemantics());
    upper.convertFromAPInt(upperInteger, /*IsSigned=*/false,
                           llvm::APFloat::rmTowardPositive);

    // Truncation admits (-2^(N-1)-1, 2^(N-1)) or (-1, 2^N). If the source
    // cannot represent the lower boundary, round up and include that value.
    // In particular, f32/f64 -> i64 must still admit the exact signed minimum.
    auto lowerPredicate = lowerStatus & llvm::APFloat::opInexact
                              ? mlir::emitc::CmpPredicate::ge
                              : mlir::emitc::CmpPredicate::gt;
    mlir::Location location = cast.getLoc();
    auto expression = mlir::emitc::ExpressionOp::create(
        builder, location, *type, mlir::ValueRange{*input},
        /*do_not_inline=*/true);
    mlir::OpBuilder::InsertionGuard guard(builder);
    builder.setInsertionPointToStart(&expression.createBody());
    mlir::Value value = expression.getRegion().front().getArgument(0);
    auto lowerConstant = mlir::emitc::ConstantOp::create(
        builder, location, floating, mlir::FloatAttr::get(floating, lower));
    auto upperConstant = mlir::emitc::ConstantOp::create(
        builder, location, floating, mlir::FloatAttr::get(floating, upper));
    auto aboveLower =
        mlir::emitc::CmpOp::create(builder, location, builder.getI1Type(),
                                   lowerPredicate, value, lowerConstant);
    auto belowUpper = mlir::emitc::CmpOp::create(
        builder, location, builder.getI1Type(), mlir::emitc::CmpPredicate::lt,
        value, upperConstant);
    auto valid = mlir::emitc::LogicalAndOp::create(
        builder, location, builder.getI1Type(), aboveLower, belowUpper);
    auto converted =
        mlir::emitc::CastOp::create(builder, location, *type, value,
                                    /*pure=*/true);
    // Both comparisons reject NaNs; the conditional keeps an invalid cast
    // unevaluated even when CIR later discards this operation's poison result.
    auto result = mlir::emitc::ConditionalOp::create(
        builder, location, *type, valid, converted,
        scalarIntegerConstant(builder, location, *type, 0));
    mlir::emitc::YieldOp::create(builder, location, result.getResult());
    values[cast.getResult()] = expression.getResult();
    return mlir::success();
  }
  case cir::CastKind::floating:
  case cir::CastKind::int_to_float:
  case cir::CastKind::int_to_bool:
  case cir::CastKind::float_to_bool:
  case cir::CastKind::bool_to_int:
  case cir::CastKind::bool_to_float:
  case cir::CastKind::ptr_to_bool:
    values[cast.getResult()] =
        mlir::emitc::CastOp::create(builder, cast.getLoc(), *type, *input);
    return mlir::success();
  case cir::CastKind::bitcast: {
    auto sourcePointer =
        mlir::dyn_cast<cir::PointerType>(cast.getSrc().getType());
    auto targetPointer = mlir::dyn_cast<cir::PointerType>(cast.getType());
    // Keep function-pointer endpoints excluded if storage support grows.
    if (sourcePointer && targetPointer &&
        !mlir::isa<cir::FuncType>(sourcePointer.getPointee()) &&
        !mlir::isa<cir::FuncType>(targetPointer.getPointee()) &&
        isSupportedStorageType(sourcePointer) &&
        isSupportedStorageType(targetPointer) &&
        (sourcePointer == targetPointer ||
         mlir::isa<cir::VoidType>(sourcePointer.getPointee()) ||
         mlir::isa<cir::VoidType>(targetPointer.getPointee()))) {
      if (sourcePointer == targetPointer) {
        values[cast.getResult()] = *input;
        return mlir::success();
      }
      // Preserve address bits without an alignment-sensitive pointer cast or
      // dereference, including when CIR discards a misaligned result. The flat
      // 64-bit target contract covers both integer conversions.
      auto addressType = builder.getIntegerType(64, /*isSigned=*/false);
      mlir::Value address =
          scalarIntegerCast(builder, cast.getLoc(), addressType, *input);
      values[cast.getResult()] =
          scalarIntegerCast(builder, cast.getLoc(), *type, address);
      return mlir::success();
    }
    [[fallthrough]];
  }
  default:
    // Numeric and broader pointer bitcasts remain unsupported.
    return cast.emitError("unsupported scalar cast kind for C++ translation: ")
           << cir::stringifyCastKind(cast.getKind());
  }
}

} // namespace

std::optional<mlir::LogicalResult>
lowerScalarOperation(mlir::Operation &operation, mlir::OpBuilder &builder,
                     llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  if (auto add = mlir::dyn_cast<cir::AddOp>(operation);
      add && add.getSaturated()) {
    operation.emitError("saturated integer arithmetic is not yet supported");
    return mlir::failure();
  }
  if (auto sub = mlir::dyn_cast<cir::SubOp>(operation);
      sub && sub.getSaturated()) {
    operation.emitError("saturated integer arithmetic is not yet supported");
    return mlir::failure();
  }
  if (mlir::isa<cir::AddOp, cir::FAddOp>(operation))
    return lowerScalarBinary<mlir::emitc::AddOp>(operation, builder, values);
  if (mlir::isa<cir::SubOp, cir::FSubOp>(operation))
    return lowerScalarBinary<mlir::emitc::SubOp>(operation, builder, values);
  if (mlir::isa<cir::MulOp, cir::FMulOp>(operation))
    return lowerScalarBinary<mlir::emitc::MulOp>(operation, builder, values);
  if (mlir::isa<cir::DivOp, cir::FDivOp>(operation))
    return lowerScalarBinary<mlir::emitc::DivOp>(operation, builder, values);
  if (mlir::isa<cir::RemOp>(operation))
    return lowerScalarBinary<mlir::emitc::RemOp>(operation, builder, values);
  if (mlir::isa<cir::AndOp>(operation))
    return lowerScalarBinary<mlir::emitc::BitwiseAndOp>(operation, builder,
                                                        values);
  if (mlir::isa<cir::OrOp>(operation))
    return lowerScalarBinary<mlir::emitc::BitwiseOrOp>(operation, builder,
                                                       values);
  if (mlir::isa<cir::XorOp>(operation))
    return lowerScalarBinary<mlir::emitc::BitwiseXorOp>(operation, builder,
                                                        values);
  if (mlir::isa<cir::IncOp, cir::DecOp, cir::MinusOp, cir::NotOp, cir::FNegOp>(
          operation))
    return lowerScalarUnary(operation, builder, values);
  if (auto stride = mlir::dyn_cast<cir::PtrStrideOp>(operation))
    return lowerPointerStride(stride, builder, values);
  if (auto difference = mlir::dyn_cast<cir::PtrDiffOp>(operation))
    return lowerPointerDifference(difference, builder, values);
  if (auto comparison = mlir::dyn_cast<cir::CmpOp>(operation))
    return lowerScalarComparison(comparison, builder, values);
  if (auto shift = mlir::dyn_cast<cir::ShiftOp>(operation))
    return lowerScalarShift(shift, builder, values);
  if (auto cast = mlir::dyn_cast<cir::CastOp>(operation))
    return lowerScalarCast(cast, builder, values);
  return std::nullopt;
}

} // namespace circc::detail
