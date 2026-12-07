#include "ArrayLowering.h"

#include "CppLowering.h"
#include "RecordLowering.h"

#include "clang/CIR/Dialect/IR/CIRDialect.h"

#include "mlir/Dialect/EmitC/IR/EmitC.h"
#include "mlir/IR/SymbolTable.h"
#include "mlir/Interfaces/DataLayoutInterfaces.h"

#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/Support/MathExtras.h"

#include <cstdint>
#include <limits>
#include <optional>

namespace {

bool hasOnlyAttributes(mlir::Operation *operation,
                       llvm::ArrayRef<llvm::StringRef> names) {
  return llvm::all_of(
      operation->getAttrs(), [names](mlir::NamedAttribute attribute) {
        return llvm::is_contained(names, attribute.getName().getValue());
      });
}

// Look through pointer chains, but leave record validation to RecordLowering.
// Its scalar-field predicate must continue rejecting arrays independently.
bool containsArrayType(mlir::Type type) {
  while (auto pointer = mlir::dyn_cast<cir::PointerType>(type))
    type = pointer.getPointee();
  return mlir::isa<cir::ArrayType>(type);
}

std::optional<int64_t> arrayStorageByteSize(mlir::Type type) {
  auto array = mlir::dyn_cast<cir::ArrayType>(type);
  if (!array)
    return std::nullopt;
  mlir::Type element = array.getElementType();
  if (auto integer = mlir::dyn_cast<cir::IntType>(element)) {
    if (integer.isBitInt() ||
        !llvm::is_contained({8U, 16U, 32U, 64U}, integer.getWidth()))
      return std::nullopt;
  } else if (!mlir::isa<cir::BoolType, cir::SingleType, cir::DoubleType>(
                 element)) {
    return std::nullopt;
  }
  uint64_t size = circc::detail::naturalAlignment(element);
  uint64_t extent = array.getSize();
  constexpr uint64_t maximum = std::numeric_limits<int64_t>::max();
  if (size == 0 || extent == 0 || extent > maximum || extent > maximum / size)
    return std::nullopt;
  // Both casts and the signed multiplication are now representable. Do not
  // query CIR ArrayType's total bit size: its unchecked product may overflow
  // even when the object's byte size fits in int64_t.
  return static_cast<int64_t>(extent) * static_cast<int64_t>(size);
}

mlir::LogicalResult checkArrayStorageType(mlir::Type type,
                                          mlir::Operation *context) {
  if (!arrayStorageByteSize(type))
    return context->emitError(
        "array storage requires a positive int64 extent and byte size, and "
        "fundamental 8/16/32/64-bit integer, bool, f32, or f64 elements");
  auto array = mlir::cast<cir::ArrayType>(type);
  mlir::DataLayout layout = mlir::DataLayout::closest(context);
  mlir::Type element = array.getElementType();
  uint64_t expected = circc::detail::naturalAlignment(element);
  auto size = layout.getTypeSize(element);
  if (size.isScalable() || size.getFixedValue() != expected ||
      layout.getTypeABIAlignment(element) != expected)
    return context->emitError(
        "array element layout must match the conventional natural scalar "
        "layout");
  return mlir::success();
}

mlir::LogicalResult checkArrayAlignment(mlir::Operation *operation,
                                        cir::ArrayType array) {
  if (mlir::Attribute attribute = operation->getAttr("alignment")) {
    auto alignment = mlir::dyn_cast<mlir::IntegerAttr>(attribute);
    if (!alignment || !alignment.getType().isInteger(64) ||
        !llvm::isPowerOf2_64(alignment.getValue().getZExtValue()) ||
        alignment.getValue().getZExtValue() >
            circc::detail::naturalAlignment(array.getElementType()))
      return operation->emitError(
          "array storage requires a positive power-of-two alignment no "
          "greater than natural element alignment");
  }
  return mlir::success();
}

bool isZeroArrayInitializer(mlir::Attribute attribute, mlir::Type type) {
  auto zero = mlir::dyn_cast<cir::ZeroAttr>(attribute);
  return zero && zero.getType() == type;
}

// Unlike the pinned CIR decay verifier, require an actual array source, exact
// element/result agreement, default address spaces, and owned storage origins.
mlir::LogicalResult checkArrayElementPointer(mlir::Value base,
                                             mlir::Type resultType,
                                             mlir::Operation *operation) {
  auto pointer = mlir::dyn_cast<cir::PointerType>(base.getType());
  auto array = pointer ? mlir::dyn_cast<cir::ArrayType>(pointer.getPointee())
                       : cir::ArrayType{};
  auto result = mlir::dyn_cast<cir::PointerType>(resultType);
  if (!array || pointer.getAddrSpace() || !result || result.getAddrSpace() ||
      result.getPointee() != array.getElementType() ||
      !mlir::isa_and_nonnull<cir::AllocaOp, cir::GetGlobalOp>(
          base.getDefiningOp()))
    return operation->emitError(
        "array element addresses require direct local/global array storage "
        "and an exact default-address-space element pointer result");
  return checkArrayStorageType(array, operation);
}

mlir::LogicalResult checkArrayDecay(cir::CastOp cast) {
  if (cast.getKind() != cir::CastKind::array_to_ptrdecay ||
      !hasOnlyAttributes(cast, {"kind"}))
    return cast.emitError("unsupported array decay attributes or kind");
  return checkArrayElementPointer(cast.getSrc(), cast.getType(), cast);
}

mlir::LogicalResult checkArrayElement(cir::GetElementOp element) {
  if (!hasOnlyAttributes(element, {}))
    return element.emitError(
        "array element addresses do not support attributes");
  if (mlir::failed(checkArrayElementPointer(element.getBase(),
                                            element.getType(), element)))
    return mlir::failure();
  auto index = mlir::dyn_cast<cir::IntType>(element.getIndex().getType());
  if (!index || index.isBitInt() ||
      !llvm::is_contained({8U, 16U, 32U, 64U}, index.getWidth()))
    return element.emitError(
        "array indices must be fundamental 8/16/32/64-bit CIR integers");
  if (index.getWidth() == 64)
    return mlir::success();
  auto constant = element.getIndex().getDefiningOp<cir::ConstantOp>();
  auto literal = constant ? mlir::dyn_cast<cir::IntAttr>(constant.getValue())
                          : cir::IntAttr{};
  // convertToIndexTy leaves narrow block arguments alone and may extend before
  // unary minus for operation results. Literal narrow integers and all 64-bit
  // integers have the same semantics when rewritten to PtrStrideOp.
  if (!literal || literal.getType() != index ||
      literal.getValue().getBitWidth() != index.getWidth() ||
      !hasOnlyAttributes(constant, {"value"}))
    return element.emitError(
        "array element addresses require 64-bit runtime indices or narrow "
        "integer literals");
  return mlir::success();
}

mlir::LogicalResult checkArrayStorageUsers(mlir::Value address) {
  for (mlir::OpOperand &use : address.getUses()) {
    if (auto cast = mlir::dyn_cast<cir::CastOp>(use.getOwner());
        cast && use.getOperandNumber() == 0 &&
        cast.getKind() == cir::CastKind::array_to_ptrdecay) {
      if (mlir::failed(checkArrayDecay(cast)))
        return mlir::failure();
      continue;
    }
    if (auto element = mlir::dyn_cast<cir::GetElementOp>(use.getOwner());
        element && use.getOperandNumber() == 0) {
      if (mlir::failed(checkArrayElement(element)))
        return mlir::failure();
      continue;
    }
    return use.getOwner()->emitError(
        "array storage addresses may be used only by checked array decay or "
        "cir.get_element; array values, copies, and escaping array pointers "
        "are not supported");
  }
  return mlir::success();
}

mlir::LogicalResult checkArrayAlloca(cir::AllocaOp alloca) {
  if (alloca.isDynamic() || alloca.getConstant() ||
      alloca.getCleanupDestSlot() || alloca.getAnnotations())
    return alloca.emitError("dynamic, const, cleanup, and annotated allocas "
                            "are not yet supported");
  if (!hasOnlyAttributes(alloca, {"name", "init", "alignment"}))
    return alloca.emitError("unsupported array alloca attributes");
  if (alloca.getAddr().getType().getAddrSpace())
    return alloca.emitError(
        "non-default array address spaces are not supported");
  if (mlir::failed(checkArrayStorageType(alloca.getAllocaType(), alloca)))
    return mlir::failure();
  if (!alloca->getAttr("alignment"))
    return alloca.emitError("array allocas require an explicit alignment");
  if (mlir::failed(checkArrayAlignment(
          alloca, mlir::cast<cir::ArrayType>(alloca.getAllocaType()))))
    return mlir::failure();
  return checkArrayStorageUsers(alloca.getAddr());
}

mlir::LogicalResult checkArrayGetGlobal(cir::GetGlobalOp getGlobal) {
  if (getGlobal.getTls() || getGlobal.getStaticLocal())
    return getGlobal.emitError("thread-local and guarded static global "
                               "addresses are not yet supported");
  if (!hasOnlyAttributes(getGlobal, {"name"}))
    return getGlobal.emitError("unsupported array global-address attributes");
  auto pointer = getGlobal.getAddr().getType();
  auto global = mlir::SymbolTable::lookupNearestSymbolFrom<cir::GlobalOp>(
      getGlobal, getGlobal.getNameAttr());
  if (!global || pointer.getAddrSpace() ||
      pointer.getPointee() != global.getSymType() || global.getAddrSpace())
    return getGlobal.emitError(
        "array global addresses require matching default-address-space "
        "globals");
  if (mlir::failed(checkArrayStorageType(global.getSymType(), getGlobal)))
    return mlir::failure();
  return checkArrayStorageUsers(getGlobal.getAddr());
}

mlir::LogicalResult checkArrayGlobal(cir::GlobalOp global) {
  // Retain the ordinary lowerGlobal linkage/visibility/ABI/metadata guards.
  // These are the pinned operation's known attributes, including false default
  // UnitProp values present in getAttrs(). Unknown attributes cannot silently
  // introduce array qualifiers or layout semantics.
  if (!hasOnlyAttributes(global,
                         {"sym_name", "global_visibility", "sym_visibility",
                          "sym_type", "linkage", "addr_space", "tls_model",
                          "dyn_tls_refs", "initial_value", "comdat", "constant",
                          "dso_local", "static_local_guard", "alignment", "ast",
                          "section", "annotations", "aliasee"}))
    return global.emitError("unsupported array global attributes");
  if (mlir::failed(checkArrayStorageType(global.getSymType(), global)) ||
      mlir::failed(checkArrayAlignment(
          global, mlir::cast<cir::ArrayType>(global.getSymType()))))
    return mlir::failure();
  if (auto initialValue = global.getInitialValue();
      initialValue &&
      !isZeroArrayInitializer(*initialValue, global.getSymType()))
    return global.emitError(
        "array global definitions require a matching #cir.zero initializer");
  return mlir::success();
}

mlir::LogicalResult checkArrayOperation(mlir::Operation *operation) {
  if (auto function = mlir::dyn_cast<cir::FuncOp>(operation)) {
    auto type = function.getFunctionType();
    for (mlir::Type input : type.getInputs())
      if (containsArrayType(input))
        return function.emitError(
            "array values and pointers to arrays are not supported in function "
            "signatures");
    if (!type.hasVoidReturn() && containsArrayType(type.getReturnType()))
      return function.emitError(
          "array values and pointers to arrays are not supported in function "
          "signatures");
  }
  if (auto global = mlir::dyn_cast<cir::GlobalOp>(operation);
      global && containsArrayType(global.getSymType())) {
    if (!mlir::isa<cir::ArrayType>(global.getSymType()))
      return global.emitError("pointer-to-array globals are not supported");
    if (mlir::failed(checkArrayGlobal(global)))
      return mlir::failure();
  }
  for (mlir::Region &region : operation->getRegions())
    for (mlir::Block &block : region)
      for (mlir::BlockArgument argument : block.getArguments())
        if (containsArrayType(argument.getType()))
          return operation->emitError(
              "array values and pointers to arrays are not supported as block "
              "arguments");
  for (mlir::Type type : operation->getResultTypes()) {
    if (!containsArrayType(type))
      continue;
    if (auto alloca = mlir::dyn_cast<cir::AllocaOp>(operation);
        alloca && mlir::isa<cir::ArrayType>(alloca.getAllocaType()))
      return checkArrayAlloca(alloca);
    if (auto getGlobal = mlir::dyn_cast<cir::GetGlobalOp>(operation);
        getGlobal &&
        mlir::isa<cir::ArrayType>(getGlobal.getAddr().getType().getPointee()))
      return checkArrayGetGlobal(getGlobal);
    return operation->emitError(
        "only direct local/global storage may produce array addresses; array "
        "SSA values and other pointers to arrays are not supported");
  }
  if (auto cast = mlir::dyn_cast<cir::CastOp>(operation);
      cast && cast.getKind() == cir::CastKind::array_to_ptrdecay)
    return checkArrayDecay(cast);
  if (auto element = mlir::dyn_cast<cir::GetElementOp>(operation))
    return checkArrayElement(element);
  return mlir::success();
}

} // namespace

namespace circc::detail {

bool isSupportedArrayStorageType(mlir::Type type) {
  return arrayStorageByteSize(type).has_value();
}

mlir::FailureOr<mlir::Type> convertArrayStorageType(mlir::Type type,
                                                    mlir::Operation *context,
                                                    mlir::OpBuilder &builder) {
  if (mlir::failed(checkArrayStorageType(type, context)))
    return mlir::failure();
  auto array = mlir::cast<cir::ArrayType>(type);
  auto element = convertType(array.getElementType(), context, builder);
  if (mlir::failed(element))
    return mlir::failure();
  int64_t shape[] = {static_cast<int64_t>(array.getSize())};
  return mlir::Type(mlir::emitc::ArrayType::get(shape, *element));
}

mlir::FailureOr<mlir::Attribute>
convertArrayGlobalInitializer(cir::GlobalOp global, mlir::OpBuilder &builder) {
  auto initialValue = global.getInitialValue();
  if (!mlir::isa<cir::ArrayType>(global.getSymType()) || !initialValue ||
      !isZeroArrayInitializer(*initialValue, global.getSymType())) {
    global.emitError(
        "array global definitions require a matching #cir.zero initializer");
    return mlir::failure();
  }
  return mlir::Attribute(
      mlir::emitc::OpaqueAttr::get(builder.getContext(), "{0}"));
}

mlir::LogicalResult prepareArrays(mlir::ModuleOp preparedModule) {
  llvm::SmallVector<cir::GetElementOp> elements;
  // Validate the whole clone, including unused storage and unreachable blocks,
  // before array normalization. No invalid storage token may reach native
  // EmitC operations even if a later lowering stage would reject its user.
  auto result = preparedModule.walk([&](mlir::Operation *operation) {
    if (mlir::failed(checkArrayOperation(operation)))
      return mlir::WalkResult::interrupt();
    if (auto element = mlir::dyn_cast<cir::GetElementOp>(operation))
      elements.push_back(element);
    return mlir::WalkResult::advance();
  });
  if (result.wasInterrupted())
    return mlir::failure();
  for (cir::GetElementOp element : elements) {
    mlir::OpBuilder builder(element);
    auto decay = cir::CastOp::create(
        builder, element.getLoc(), element.getType(),
        cir::CastKind::array_to_ptrdecay, element.getBase());
    auto stride =
        cir::PtrStrideOp::create(builder, element.getLoc(), element.getType(),
                                 decay.getResult(), element.getIndex());
    element.getResult().replaceAllUsesWith(stride.getResult());
    element.erase();
  }
  return mlir::success();
}

std::optional<mlir::LogicalResult>
lowerArrayOperation(mlir::Operation &operation, mlir::OpBuilder &builder,
                    llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  if (auto alloca = mlir::dyn_cast<cir::AllocaOp>(operation);
      alloca && mlir::isa<cir::ArrayType>(alloca.getAllocaType())) {
    if (mlir::failed(checkArrayAlloca(alloca)))
      return mlir::failure();
    auto type =
        convertArrayStorageType(alloca.getAllocaType(), alloca, builder);
    if (mlir::failed(type))
      return mlir::failure();
    auto object = mlir::emitc::VariableOp::create(
        builder, alloca.getLoc(), *type,
        mlir::emitc::OpaqueAttr::get(builder.getContext(), ""));
    values[alloca.getAddr()] = object.getResult();
    return mlir::success();
  }
  if (auto getGlobal = mlir::dyn_cast<cir::GetGlobalOp>(operation);
      getGlobal &&
      mlir::isa<cir::ArrayType>(getGlobal.getAddr().getType().getPointee())) {
    if (mlir::failed(checkArrayGetGlobal(getGlobal)))
      return mlir::failure();
    auto type = convertArrayStorageType(
        getGlobal.getAddr().getType().getPointee(), getGlobal, builder);
    if (mlir::failed(type))
      return mlir::failure();
    mlir::OperationState state(getGlobal.getLoc(),
                               mlir::emitc::GetGlobalOp::getOperationName());
    state.addAttribute("name", getGlobal.getNameAttr());
    state.addTypes(*type);
    values[getGlobal.getAddr()] = builder.create(state)->getResult(0);
    return mlir::success();
  }
  if (auto cast = mlir::dyn_cast<cir::CastOp>(operation);
      cast && cast.getKind() == cir::CastKind::array_to_ptrdecay) {
    if (mlir::failed(checkArrayDecay(cast)))
      return mlir::failure();
    auto object = lookup(cast.getSrc(), cast, values);
    auto sourcePointer = mlir::cast<cir::PointerType>(cast.getSrc().getType());
    auto storageType =
        convertArrayStorageType(sourcePointer.getPointee(), cast, builder);
    auto type = convertType(cast.getType(), cast, builder);
    if (mlir::failed(object) || mlir::failed(storageType) || mlir::failed(type))
      return mlir::failure();
    if ((*object).getType() != *storageType) {
      cast.emitError("array decay requires a native EmitC array object");
      return mlir::failure();
    }
    values[cast.getResult()] = mlir::emitc::CastOp::create(
        builder, cast.getLoc(), *type, *object, /*pure=*/true);
    return mlir::success();
  }
  if (mlir::isa<cir::GetElementOp>(operation)) {
    operation.emitError(
        "array element addresses must be normalized before EmitC lowering");
    return mlir::failure();
  }
  return std::nullopt;
}

} // namespace circc::detail
