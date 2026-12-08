#include "ArrayLowering.h"
#include "CppLowering.h"
#include "RecordLowering.h"

#include "clang/CIR/Dialect/IR/CIRDialect.h"

#include "mlir/Dialect/EmitC/IR/EmitC.h"

namespace circc::detail {
namespace {

mlir::LogicalResult
lowerMemberAddress(cir::GetMemberOp member, mlir::OpBuilder &builder,
                   llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  auto record =
      mlir::dyn_cast<cir::StructType>(member.getAddrTy().getPointee());
  if (!record || record.isIncomplete() ||
      member.getIndex() >= record.getNumElements())
    return member.emitError("member addresses require a supported complete "
                            "struct type");
  auto array = mlir::dyn_cast<cir::ArrayType>(member.getType().getPointee());
  if (array && mlir::failed(checkArrayMemberAddress(member)))
    return mlir::failure();
  // Only a checked array member is represented by a scalar first-element
  // pointer. General type conversion continues to reject pointers to arrays.
  auto pointer =
      array ? cir::PointerType::get(array.getElementType()) : member.getType();
  auto base = lookup(member.getAddr(), member, values);
  auto resultType = convertType(pointer, member, builder);
  if (mlir::failed(base) || mlir::failed(resultType))
    return mlir::failure();

  auto addressType = mlir::IntegerType::get(builder.getContext(), 64,
                                            mlir::IntegerType::Unsigned);
  auto location = member.getLoc();
  auto arguments = builder.getArrayAttr(
      {mlir::emitc::OpaqueAttr::get(builder.getContext(),
                                    "struct " + getRecordTypeName(record)),
       mlir::emitc::OpaqueAttr::get(builder.getContext(),
                                    getRecordFieldName(member.getIndex()))});
  auto offset = mlir::emitc::CallOpaqueOp::create(
      builder, location, mlir::TypeRange{addressType}, "offsetof",
      mlir::ValueRange{}, arguments);
  // CIR's inbounds member GEP can produce deferred poison. Address calculation
  // must not eagerly dereference a null/invalid base when its result is unused.
  // As with pointer strides, this uses the flat integral 64-bit target profile.
  auto address = mlir::emitc::CastOp::create(builder, location, addressType,
                                             *base, /*pure=*/true);
  auto sum = mlir::emitc::AddOp::create(builder, location, addressType, address,
                                        offset.getResult(0));
  values[member.getResult()] = mlir::emitc::CastOp::create(
      builder, location, *resultType, sum, /*pure=*/true);
  return mlir::success();
}

mlir::LogicalResult
lowerExtractMember(cir::ExtractMemberOp member, mlir::OpBuilder &builder,
                   llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  if (!mlir::isa<cir::StructType>(member.getRecord().getType()))
    return member.emitError("member extraction requires a struct value");
  auto record = lookup(member.getRecord(), member, values);
  auto type = convertType(member.getType(), member, builder);
  if (mlir::failed(record) || mlir::failed(type))
    return mlir::failure();
  mlir::OperationState state(member.getLoc(),
                             mlir::emitc::MemberOp::getOperationName());
  state.addOperands(*record);
  state.addTypes(*type);
  state.addAttribute(
      "member", builder.getStringAttr(getRecordFieldName(member.getIndex())));
  values[member.getResult()] = builder.create(state)->getResult(0);
  return mlir::success();
}

mlir::LogicalResult
lowerRecordCopy(cir::CopyOp copy, mlir::OpBuilder &builder,
                llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  if (copy.getIsVolatile() || copy.getSkipTailPadding())
    return copy.emitError("volatile and tail-padding-skipping record copies "
                          "are not yet supported");
  auto record = mlir::dyn_cast<cir::StructType>(copy.getType().getPointee());
  if (!record || record.isIncomplete())
    return copy.emitError("copies require a supported complete struct type");
  auto destination = lookup(copy.getDst(), copy, values);
  auto source = lookup(copy.getSrc(), copy, values);
  if (mlir::failed(destination) || mlir::failed(source))
    return mlir::failure();
  auto sizeType = mlir::IntegerType::get(builder.getContext(), 64,
                                         mlir::IntegerType::Unsigned);
  auto arguments = builder.getArrayAttr({mlir::emitc::OpaqueAttr::get(
      builder.getContext(), "struct " + getRecordTypeName(record))});
  auto size = mlir::emitc::CallOpaqueOp::create(
      builder, copy.getLoc(), mlir::TypeRange{sizeType}, "sizeof",
      mlir::ValueRange{}, arguments);
  // Unlike C memcpy, LLVM memcpy also permits identical source/destination.
  // memmove preserves all bytes (including padding) and handles that case.
  mlir::emitc::CallOpaqueOp::create(
      builder, copy.getLoc(), mlir::TypeRange{}, "memmove",
      mlir::ValueRange{*destination, *source, size.getResult(0)});
  return mlir::success();
}

} // namespace

std::optional<mlir::LogicalResult>
lowerRecordOperation(mlir::Operation &operation, mlir::OpBuilder &builder,
                     llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  if (auto member = mlir::dyn_cast<cir::GetMemberOp>(operation))
    return lowerMemberAddress(member, builder, values);
  if (auto member = mlir::dyn_cast<cir::ExtractMemberOp>(operation))
    return lowerExtractMember(member, builder, values);
  if (auto copy = mlir::dyn_cast<cir::CopyOp>(operation))
    return lowerRecordCopy(copy, builder, values);
  return std::nullopt;
}

} // namespace circc::detail
