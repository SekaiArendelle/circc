#include "ArrayLowering.h"

#include "CppLowering.h"
#include "RecordLowering.h"

#include "clang/Basic/LangOptions.h"
#include "clang/CIR/Dialect/IR/CIRDialect.h"

#include "mlir/Dialect/EmitC/IR/EmitC.h"
#include "mlir/IR/AttrTypeSubElements.h"
#include "mlir/IR/Dominance.h"
#include "mlir/IR/SymbolTable.h"
#include "mlir/IR/Verifier.h"
#include "mlir/Interfaces/DataLayoutInterfaces.h"

#include "llvm/ADT/APFloat.h"
#include "llvm/ADT/APInt.h"
#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallString.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/Support/MathExtras.h"
#include "llvm/Support/raw_ostream.h"

#include <cstdint>
#include <limits>
#include <optional>
#include <string>

namespace {

bool hasOnlyAttributes(mlir::Operation *operation,
                       llvm::ArrayRef<llvm::StringRef> names) {
  return llvm::all_of(
      operation->getAttrs(), [names](mlir::NamedAttribute attribute) {
        return llvm::is_contained(names, attribute.getName().getValue());
      });
}

// Look through pointer chains, but leave record validation to RecordLowering.
// Its field-only storage contract does not admit general array values/pointees.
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
        alignment.getValue().isNegative() ||
        !llvm::isPowerOf2_64(alignment.getValue().getZExtValue()))
      return operation->emitError(
          "array storage requires a positive power-of-two alignment");
    uint64_t requested = alignment.getValue().getZExtValue();
    uint64_t natural = circc::detail::naturalAlignment(array.getElementType());
    auto bytes = arrayStorageByteSize(array);
    if (requested > natural && (requested != 16 || !bytes || *bytes < 16))
      return operation->emitError(
          "array storage supports natural alignment or align(16) for at "
          "least 16 bytes of array elements");
  }
  return mlir::success();
}

// Call only after checkArrayAlignment. The representation, rather than the
// scalar type converter or an access promise, must supply this alignment.
bool needsAlignedArrayStorage(mlir::Operation *operation) {
  auto alignment = operation->getAttrOfType<mlir::IntegerAttr>("alignment");
  return alignment && alignment.getValue().getZExtValue() == 16;
}

llvm::StringRef arrayAlign16Specifier(const clang::LangOptions &options) {
  return !options.CPlusPlus && !options.C23 ? "_Alignas(16)" : "alignas(16)";
}

std::string alignedArrayStorageName(cir::ArrayType array) {
  mlir::Type element = array.getElementType();
  std::string name = "circc_array_storage_";
  if (auto integer = mlir::dyn_cast<cir::IntType>(element)) {
    name += integer.isSigned() ? "i" : "u";
    name += std::to_string(integer.getWidth());
  } else if (mlir::isa<cir::BoolType>(element)) {
    name += "bool";
  } else {
    name += mlir::isa<cir::SingleType>(element) ? "f32" : "f64";
  }
  return name + "_" + std::to_string(array.getSize());
}

// A null prefix represents #cir.zero. A non-null prefix has already been
// checked element by element; omitted elements are typed positive zero.
struct ArrayInitializer {
  mlir::ArrayAttr prefix;
  uint64_t zeroSuffix;

  uint64_t prefixSize() const { return prefix ? prefix.size() : 0; }
};

bool isArrayElementInitializer(mlir::Attribute attribute, mlir::Type element) {
  if (auto type = mlir::dyn_cast<cir::IntType>(element)) {
    auto integer = mlir::dyn_cast<cir::IntAttr>(attribute);
    return integer && integer.getType() == type &&
           integer.getValue().getBitWidth() == type.getWidth();
  }
  if (mlir::isa<cir::BoolType>(element)) {
    auto boolean = mlir::dyn_cast<cir::BoolAttr>(attribute);
    return boolean && boolean.getType() == element;
  }
  auto floating = mlir::dyn_cast<cir::FPAttr>(attribute);
  if (!floating || floating.getType() != element ||
      !floating.getValue().isFinite())
    return false;
  const auto &semantics = mlir::isa<cir::SingleType>(element)
                              ? llvm::APFloat::IEEEsingle()
                              : llvm::APFloat::IEEEdouble();
  return &floating.getValue().getSemantics() == &semantics;
}

mlir::FailureOr<ArrayInitializer>
checkArrayInitializer(mlir::Attribute attribute, cir::ArrayType array,
                      mlir::Operation *context) {
  if (mlir::failed(checkArrayStorageType(array, context)))
    return mlir::failure();
  if (auto zero = mlir::dyn_cast<cir::ZeroAttr>(attribute);
      zero && zero.getType() == array)
    return ArrayInitializer{{}, array.getSize()};
  auto list = mlir::dyn_cast<cir::ConstArrayAttr>(attribute);
  if (!list || list.getType() != array) {
    context->emitError(
        "array initializer requires matching #cir.zero or a typed primitive "
        "constant list or byte string");
    return mlir::failure();
  }
  // The native verifier checks only the outer element's integer width for a
  // StringAttr. The payload is already decoded bytes, and its type describes
  // the explicit prefix, not the complete storage object.
  if (auto string = mlir::dyn_cast<mlir::StringAttr>(list.getElts())) {
    auto element = mlir::dyn_cast<cir::IntType>(array.getElementType());
    auto prefixType = mlir::dyn_cast<cir::ArrayType>(string.getType());
    if (!element || element.isBitInt() || element.getWidth() != 8 ||
        !prefixType || prefixType.getElementType() != element ||
        prefixType.getSize() != string.size()) {
      context->emitError(
          "byte-string initializers require fundamental s8/u8 storage and "
          "an exactly typed prefix array matching the decoded byte count");
      return mlir::failure();
    }
    int suffix = list.getTrailingZerosNum();
    if (suffix < 0 || string.size() > array.getSize() ||
        static_cast<uint64_t>(suffix) != array.getSize() - string.size()) {
      context->emitError(
          "byte-string initializers require a nonnegative exact zero suffix "
          "and a decoded byte count within the storage extent");
      return mlir::failure();
    }
    // Interpret raw bits with the checked CIR element's signedness. In
    // particular, signed high bytes must print as negative numeric tokens.
    // Work and allocation depend only on the explicit payload, never suffix.
    llvm::SmallVector<mlir::Attribute> bytes;
    bytes.reserve(string.size());
    for (char byte : string.getValue())
      bytes.push_back(cir::IntAttr::get(
          element, llvm::APInt(8, static_cast<unsigned char>(byte))));
    return ArrayInitializer{mlir::ArrayAttr::get(array.getContext(), bytes),
                            static_cast<uint64_t>(suffix)};
  }
  auto prefix = mlir::dyn_cast<mlir::ArrayAttr>(list.getElts());
  // Do not add an int suffix to size_t or narrow the extent to int. The pinned
  // verifier does not reject every malformed scalar attr, and its parser and
  // convenience builder have narrower count arithmetic than array storage.
  int suffix = list.getTrailingZerosNum();
  if (!prefix || suffix < 0 || prefix.size() > array.getSize() ||
      static_cast<uint64_t>(suffix) != array.getSize() - prefix.size()) {
    context->emitError(
        "array initializer requires a nonnegative exact zero suffix and a "
        "list whose count matches its extent");
    return mlir::failure();
  }
  for (mlir::Attribute value : prefix)
    if (!isArrayElementInitializer(value, array.getElementType())) {
      context->emitError(
          "array initializer elements must be exactly typed CIR integers, "
          "booleans, or finite f32/f64 values");
      return mlir::failure();
    }
  return ArrayInitializer{prefix, static_cast<uint64_t>(suffix)};
}

// This printer's input is exclusively a checked primitive array-list element.
// Keep brace syntax out of scalar LiteralOp conversion. Integer extremes use
// the existing scalar spelling, and floats follow the pinned EmitC printer's
// round-trip precision and single-precision suffix, including negative zero.
void printArrayInitializerElement(llvm::raw_ostream &output,
                                  mlir::Attribute attribute) {
  if (auto integer = mlir::dyn_cast<cir::IntAttr>(attribute)) {
    if (integer.getBitWidth() == 64) {
      if (integer.isSigned() && integer.getValue().isMinSignedValue()) {
        output << "(-9223372036854775807LL - 1LL)";
        return;
      }
      if (integer.isUnsigned() && integer.getValue().isNegative()) {
        output << integer.getUInt() << "ULL";
        return;
      }
    }
    llvm::SmallString<32> token;
    integer.getValue().toString(token, 10, integer.isSigned(), false);
    output << token;
    return;
  }
  if (auto boolean = mlir::dyn_cast<cir::BoolAttr>(attribute)) {
    output << (boolean.getValue() ? "true" : "false");
    return;
  }
  auto floating = mlir::cast<cir::FPAttr>(attribute);
  const llvm::APFloat &value = floating.getValue();
  if (value.isZero()) {
    output << (value.isNegative() ? "-0.0" : "0.0");
  } else {
    llvm::SmallString<128> token;
    value.toString(token, 0, 0, false);
    output << token;
    if (llvm::StringRef(token).find_first_of(".eE") == llvm::StringRef::npos)
      output << ".0";
  }
  if (mlir::isa<cir::SingleType>(floating.getType()))
    output << 'f';
}

// Check the origin independently of its users, including unused GetMemberOps.
// Module-specific record layout/ABI checks remain in lowerRecordDeclarations.
mlir::LogicalResult checkArrayMemberStorage(cir::GetMemberOp member) {
  if (member->getNumOperands() != 1 || member->getNumResults() != 1 ||
      member->getNumRegions() != 0 || member->getNumSuccessors() != 0 ||
      !hasOnlyAttributes(member, {"name", "index_attr"}))
    return member.emitError(
        "unsupported array member address attributes or shape");
  auto name = member->getAttrOfType<mlir::StringAttr>("name");
  auto index = member->getAttrOfType<mlir::IntegerAttr>("index_attr");
  auto base = mlir::dyn_cast<cir::PointerType>(member->getOperand(0).getType());
  auto result =
      mlir::dyn_cast<cir::PointerType>(member->getResult(0).getType());
  auto record = base ? mlir::dyn_cast<cir::StructType>(base.getPointee())
                     : cir::StructType{};
  auto array = result ? mlir::dyn_cast<cir::ArrayType>(result.getPointee())
                      : cir::ArrayType{};
  if (!name || !index || !index.getType().isIndex() ||
      index.getValue().isNegative() || !record || record.isIncomplete() ||
      !circc::detail::isSupportedStorageType(record) || base.getAddrSpace() ||
      !array || result.getAddrSpace() ||
      index.getValue().getZExtValue() >= record.getNumElements() ||
      record.getMembers()[index.getValue().getZExtValue()] != array)
    return member.emitError(
        "array member addresses require an exact field index/type of a "
        "supported complete record and default-address-space pointers");
  return checkArrayStorageType(array, member);
}

// Unlike the pinned CIR decay verifier, require an actual array source, exact
// element/result agreement, default address spaces, and a checked direct
// origin.
mlir::LogicalResult checkArrayElementPointer(mlir::Value base,
                                             mlir::Type resultType,
                                             mlir::Operation *operation) {
  auto pointer = mlir::dyn_cast<cir::PointerType>(base.getType());
  auto array = pointer ? mlir::dyn_cast<cir::ArrayType>(pointer.getPointee())
                       : cir::ArrayType{};
  auto result = mlir::dyn_cast<cir::PointerType>(resultType);
  if (!array || pointer.getAddrSpace() || !result || result.getAddrSpace() ||
      result.getPointee() != array.getElementType() ||
      !mlir::isa_and_nonnull<cir::AllocaOp, cir::GetGlobalOp, cir::GetMemberOp>(
          base.getDefiningOp()))
    return operation->emitError(
        "array element addresses require direct local/global storage or a "
        "checked record array field and an exact default-address-space "
        "element pointer result");
  if (auto member = base.getDefiningOp<cir::GetMemberOp>())
    return checkArrayMemberStorage(member);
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

mlir::LogicalResult checkArrayAllocaStorage(cir::AllocaOp alloca) {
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
  if (needsAlignedArrayStorage(alloca)) {
    uint64_t bytes = *arrayStorageByteSize(alloca.getAllocaType());
    uint64_t padding = (16 - bytes % 16) % 16;
    if (bytes >
        static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) - padding)
      return alloca.emitError(
          "aligned local array wrapper size must fit in int64_t");
  }
  return mlir::success();
}

mlir::LogicalResult checkArrayAlloca(cir::AllocaOp alloca) {
  if (mlir::failed(checkArrayAllocaStorage(alloca)))
    return mlir::failure();
  return checkArrayStorageUsers(alloca.getAddr());
}

mlir::LogicalResult checkArrayGetGlobalStorage(cir::GetGlobalOp getGlobal) {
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
  return mlir::success();
}

mlir::LogicalResult checkArrayGetGlobal(cir::GetGlobalOp getGlobal) {
  if (mlir::failed(checkArrayGetGlobalStorage(getGlobal)))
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
      mlir::failed(checkArrayInitializer(
          *initialValue, mlir::cast<cir::ArrayType>(global.getSymType()),
          global)))
    return mlir::failure();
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
    if (auto member = mlir::dyn_cast<cir::GetMemberOp>(operation))
      return circc::detail::checkArrayMemberAddress(member);
    return operation->emitError(
        "only direct local/global storage and checked record array fields may "
        "produce array addresses; array SSA values and other pointers to "
        "arrays are not supported");
  }
  if (auto cast = mlir::dyn_cast<cir::CastOp>(operation);
      cast && cast.getKind() == cir::CastKind::array_to_ptrdecay)
    return checkArrayDecay(cast);
  if (auto element = mlir::dyn_cast<cir::GetElementOp>(operation))
    return checkArrayElement(element);
  return mlir::success();
}

struct ArrayInitializationPlan {
  struct Copy {
    cir::CopyOp operation;
    cir::AllocaOp destination;
    ArrayInitializer initializer;
  };

  llvm::SmallVector<Copy> copies;
  llvm::SmallVector<cir::GetGlobalOp> addresses;
  llvm::SmallVector<cir::GlobalOp> backings;
  llvm::DenseSet<mlir::Operation *> consumed;
};

mlir::LogicalResult checkInitializerCopyAlignment(cir::CopyOp copy,
                                                  llvm::StringRef name,
                                                  uint64_t guaranteed) {
  mlir::Attribute attribute = copy->getAttr(name);
  if (!attribute)
    return mlir::success();
  auto alignment = mlir::dyn_cast<mlir::IntegerAttr>(attribute);
  if (!alignment || !alignment.getType().isInteger(64) ||
      alignment.getValue().isNegative() ||
      !llvm::isPowerOf2_64(alignment.getValue().getZExtValue()) ||
      alignment.getValue().getZExtValue() > guaranteed)
    return copy.emitError(
        "array initializer copy alignment exceeds proven array storage "
        "alignment or is not a positive power of two");
  return mlir::success();
}

uint64_t guaranteedArrayStorageAlignment(mlir::Operation *operation,
                                         cir::ArrayType array) {
  return needsAlignedArrayStorage(operation)
             ? 16
             : circc::detail::naturalAlignment(array.getElementType());
}

mlir::LogicalResult checkSyntheticArrayBacking(cir::GlobalOp global) {
  // This prefix identifies the frontend vocabulary; it is not the proof that
  // the symbol is disposable. All symbol/address uses are checked separately.
  if (!global.getSymName().starts_with("__const.") ||
      global.getLinkage() != cir::GlobalLinkageKind::PrivateLinkage ||
      !global.getSymVisibility() || *global.getSymVisibility() != "private" ||
      !global.getConstant() || !global.getInitialValue() ||
      global.getGlobalVisibility() != cir::VisibilityKind::Default ||
      global.getComdat() || global.getDsoLocal() || global.getAddrSpace() ||
      global.getTlsModel() || global.getDynTlsRefs() ||
      global.getStaticLocalGuard() || global.getAst() || global.getSection() ||
      global.getAnnotations() || global.getAliasee() ||
      !global.getCtorRegion().empty() || !global.getDtorRegion().empty() ||
      !hasOnlyAttributes(global,
                         {"sym_name", "sym_type", "sym_visibility",
                          "global_visibility", "linkage", "constant", "comdat",
                          "dso_local", "initial_value", "alignment"}))
    return global.emitError(
        "array initializer copies require an immutable private synthetic "
        "backing definition without ABI or metadata attributes");
  return checkArrayGlobal(global);
}

mlir::LogicalResult
preflightArrayInitializationCopy(cir::CopyOp copy,
                                 mlir::DominanceInfo &dominance,
                                 ArrayInitializationPlan &plan) {
  if (copy->getNumOperands() != 2 || copy->getNumResults() != 0 ||
      copy->getNumRegions() != 0 || copy->getNumSuccessors() != 0 ||
      copy.getIsVolatile() || copy.getSkipTailPadding() ||
      !hasOnlyAttributes(copy, {"src_alignment", "dst_alignment", "is_volatile",
                                "skip_tail_padding"}))
    return copy.emitError(
        "array initializer copies do not support flags or metadata");
  auto alloca = copy.getDst().getDefiningOp<cir::AllocaOp>();
  auto source = copy.getSrc().getDefiningOp<cir::GetGlobalOp>();
  auto pointer = mlir::dyn_cast<cir::PointerType>(copy.getDst().getType());
  auto array = pointer ? mlir::dyn_cast<cir::ArrayType>(pointer.getPointee())
                       : cir::ArrayType{};
  if (!array || pointer.getAddrSpace() ||
      copy.getSrc().getType() != copy.getDst().getType() || !alloca ||
      !source || !alloca.getInit() || alloca->getBlock() != copy->getBlock() ||
      !alloca->isBeforeInBlock(copy) || plan.consumed.contains(alloca))
    return copy.emitError(
        "array copies are supported only as one direct initialization of a "
        "mutable init alloca from a synthetic backing global");
  if (mlir::failed(checkArrayAllocaStorage(alloca)) ||
      mlir::failed(checkArrayGetGlobalStorage(source)))
    return mlir::failure();
  auto function = alloca->getParentOfType<cir::FuncOp>();
  if (!function || source->getParentOfType<cir::FuncOp>() != function ||
      !dominance.hasSSADominance(copy->getBlock()) ||
      !dominance.dominates(source.getAddr(), copy))
    return copy.emitError(
        "array initializer addresses must dominate their initialization in "
        "one function");
  auto bytes = arrayStorageByteSize(array);
  // CopyOp::getCopySizeInBytes returns unsigned. Never call it to test this
  // bound: the conversion would already have truncated a larger byte size.
  if (!bytes ||
      static_cast<uint64_t>(*bytes) > std::numeric_limits<uint32_t>::max() ||
      static_cast<uint64_t>(*bytes) > std::numeric_limits<unsigned>::max())
    return copy.emitError(
        "array initializer copies require a byte size representable by "
        "uint32_t and unsigned");
  auto global = mlir::SymbolTable::lookupNearestSymbolFrom<cir::GlobalOp>(
      source, source.getNameAttr());
  if (!global || mlir::failed(checkSyntheticArrayBacking(global)))
    return mlir::failure();
  auto initializer =
      checkArrayInitializer(*global.getInitialValue(), array, global);
  if (mlir::failed(initializer))
    return mlir::failure();
  if (mlir::failed(checkInitializerCopyAlignment(
          copy, "src_alignment",
          guaranteedArrayStorageAlignment(global, array))) ||
      mlir::failed(checkInitializerCopyAlignment(
          copy, "dst_alignment",
          guaranteedArrayStorageAlignment(alloca, array))))
    return mlir::failure();

  // Exactly this syntactic copy may use the destination as a whole array.
  // Every other address use must be a supported decay/element address after
  // initialization. This also excludes reads/escapes before the copy and a
  // second copy, even when a pointer derived from that use is only read later.
  for (mlir::OpOperand &use : alloca.getAddr().getUses()) {
    mlir::Operation *user = use.getOwner();
    if (user == copy && use.getOperandNumber() == 0)
      continue;
    if (user->getParentOfType<cir::FuncOp>() != function ||
        !dominance.hasSSADominance(user->getBlock()) ||
        !dominance.dominates(copy.getOperation(), user))
      return user->emitError(
          "array initialization must dominate every destination address use");
    if (auto cast = mlir::dyn_cast<cir::CastOp>(user);
        cast && use.getOperandNumber() == 0 &&
        cast.getKind() == cir::CastKind::array_to_ptrdecay) {
      if (mlir::failed(checkArrayDecay(cast)))
        return mlir::failure();
      continue;
    }
    if (auto element = mlir::dyn_cast<cir::GetElementOp>(user);
        element && use.getOperandNumber() == 0) {
      if (mlir::failed(checkArrayElement(element)))
        return mlir::failure();
      continue;
    }
    return user->emitError(
        "array initializer destination has another whole-array or "
        "unsupported address use");
  }
  plan.copies.push_back({copy, alloca, *initializer});
  plan.consumed.insert(copy);
  plan.consumed.insert(alloca);
  if (plan.consumed.insert(source).second)
    plan.addresses.push_back(source);
  if (plan.consumed.insert(global).second)
    plan.backings.push_back(global);
  return mlir::success();
}

bool referencesArraySymbol(mlir::Attribute attribute, llvm::StringRef name) {
  bool found = false;
  attribute.walk([&](mlir::SymbolRefAttr reference) {
    found |= reference.getRootReference().getValue() == name;
  });
  return found;
}

// SymbolTable enumeration and replacement stop at nested symbol tables, and
// unknown region operations cannot establish a scope contract for this slice.
mlir::LogicalResult checkFlatArraySymbolScope(mlir::ModuleOp preparedModule) {
  auto scopes = preparedModule.walk([&](mlir::Operation *operation) {
    if (operation != preparedModule.getOperation() &&
        operation->hasTrait<mlir::OpTrait::SymbolTable>()) {
      operation->emitError(
          "nested symbol tables are unsupported during array initializer "
          "preflight");
      return mlir::WalkResult::interrupt();
    }
    if (!operation->isRegistered() && operation->getNumRegions() != 0) {
      operation->emitError(
          "unknown region scopes are unsupported during array symbol "
          "preflight");
      return mlir::WalkResult::interrupt();
    }
    return mlir::WalkResult::advance();
  });
  return mlir::failure(scopes.wasInterrupted());
}

// These references lie outside the native symbol-use enumeration. Both
// erasing a consumed initializer backing and renaming retained literal storage
// require this same proof. Keep operation and block-argument locations
// explicit.
mlir::LogicalResult checkArraySymbolMetadata(mlir::ModuleOp preparedModule,
                                             llvm::StringRef name,
                                             mlir::Operation *context) {
  if (referencesArraySymbol(preparedModule->getAttrDictionary(), name))
    return context->emitError(
        "array backing symbols cannot be referenced by module metadata");
  auto locations = preparedModule.walk([&](mlir::Operation *operation) {
    bool references = referencesArraySymbol(operation->getLoc(), name);
    for (mlir::Region &region : operation->getRegions())
      for (mlir::Block &block : region)
        for (mlir::BlockArgument argument : block.getArguments())
          references |= referencesArraySymbol(argument.getLoc(), name);
    if (references) {
      operation->emitError(
          "array backing symbols cannot be referenced by location metadata");
      return mlir::WalkResult::interrupt();
    }
    return mlir::WalkResult::advance();
  });
  return mlir::failure(locations.wasInterrupted());
}

mlir::LogicalResult preflightArrayInitializers(mlir::ModuleOp preparedModule,
                                               ArrayInitializationPlan &plan) {
  mlir::DominanceInfo dominance(preparedModule);
  auto result = preparedModule.walk([&](cir::CopyOp copy) {
    if ((containsArrayType(copy.getSrc().getType()) ||
         containsArrayType(copy.getDst().getType())) &&
        mlir::failed(preflightArrayInitializationCopy(copy, dominance, plan)))
      return mlir::WalkResult::interrupt();
    return mlir::WalkResult::advance();
  });
  if (result.wasInterrupted())
    return mlir::failure();
  if (plan.copies.empty())
    return mlir::success();

  if (mlir::failed(checkFlatArraySymbolScope(preparedModule)))
    return mlir::failure();
  for (cir::GlobalOp global : plan.backings) {
    auto uses = mlir::SymbolTable::getSymbolUses(global, preparedModule);
    if (!uses) {
      global.emitError("cannot enumerate all array backing symbol uses");
      return mlir::failure();
    }
    for (const mlir::SymbolTable::SymbolUse &use : *uses) {
      auto address = mlir::dyn_cast<cir::GetGlobalOp>(use.getUser());
      if (!address || !plan.consumed.contains(address) ||
          use.getSymbolRef() != address.getNameAttr() ||
          mlir::SymbolTable::lookupNearestSymbolFrom<cir::GlobalOp>(
              address, address.getNameAttr()) != global)
        return use.getUser()->emitError(
            "every array backing symbol use must be a consumed initializer "
            "address");
    }
    if (mlir::failed(checkArraySymbolMetadata(preparedModule,
                                              global.getSymName(), global)))
      return mlir::failure();
  }
  for (cir::GetGlobalOp address : plan.addresses)
    for (mlir::OpOperand &use : address.getAddr().getUses()) {
      auto copy = mlir::dyn_cast<cir::CopyOp>(use.getOwner());
      if (!copy || !plan.consumed.contains(copy) ||
          use.getOperandNumber() != 1 || copy.getSrc() != address.getAddr())
        return use.getOwner()->emitError(
            "array backing addresses may be used only as consumed "
            "initializer-copy sources");
    }
  return mlir::success();
}

bool isRetainedStringName(llvm::StringRef name) {
  if (name == ".str")
    return true;
  if (!name.consume_front(".str.") || name.empty() || name.front() < '1' ||
      name.front() > '9')
    return false;
  // Recognize canonical positive decimal spelling without narrowing/parsing
  // its value. Leading zeroes, signs, and additional punctuation are excluded.
  return llvm::all_of(name.drop_front(), [](char character) {
    return character >= '0' && character <= '9';
  });
}

mlir::LogicalResult checkRetainedStringDefinition(cir::GlobalOp global) {
  if (global->getNumOperands() != 0 || global->getNumResults() != 0 ||
      global->getNumSuccessors() != 0 || global->getNumRegions() != 2 ||
      global.getLinkage() != cir::GlobalLinkageKind::PrivateLinkage ||
      !global.getSymVisibility() || *global.getSymVisibility() != "private" ||
      !global.getConstant() || !global.getInitialValue() ||
      global.getGlobalVisibility() != cir::VisibilityKind::Default ||
      global.getComdat() || global.getAddrSpace() || global.getTlsModel() ||
      global.getDynTlsRefs() || global.getStaticLocalGuard() ||
      global.getAst() || global.getSection() || global.getAnnotations() ||
      global.getAliasee() || !global.getCtorRegion().empty() ||
      !global.getDtorRegion().empty() ||
      !hasOnlyAttributes(global,
                         {"sym_name", "sym_type", "sym_visibility",
                          "global_visibility", "linkage", "constant", "comdat",
                          "dso_local", "initial_value", "alignment"}))
    return global.emitError(
        "retained strings require immutable private definitions without "
        "unsupported ABI or metadata attributes");
  // dso_local is ordinary producer metadata; lowerGlobal's existing policy
  // lets recompilation choose binding. False default UnitProps are allowed.
  auto array = mlir::dyn_cast<cir::ArrayType>(global.getSymType());
  auto element = array ? mlir::dyn_cast<cir::IntType>(array.getElementType())
                       : cir::IntType{};
  if (!element || element.isBitInt() || element.getWidth() != 8)
    return global.emitError(
        "retained strings require positive fundamental s8/u8 array storage");
  mlir::Attribute initializer = *global.getInitialValue();
  auto list = mlir::dyn_cast<cir::ConstArrayAttr>(initializer);
  if (!mlir::isa<cir::ZeroAttr>(initializer) &&
      (!list || !mlir::isa<mlir::StringAttr>(list.getElts())))
    return global.emitError(
        "retained strings require a checked byte-string or zero initializer");
  // Includes exact outer/storage type, positive extent/bytes, prefix/count,
  // conventional layout, and the unchanged bounded alignment checks.
  return checkArrayGlobal(global);
}

struct RetainedStringPlan {
  struct Literal {
    cir::GlobalOp global;
    mlir::StringAttr oldName;
    mlir::StringAttr newName;
    llvm::SmallVector<cir::GetGlobalOp> addresses;
  };
  llvm::SmallVector<Literal> literals;
};

mlir::LogicalResult preflightRetainedStrings(mlir::ModuleOp preparedModule,
                                             mlir::ModuleOp sourceModule,
                                             RetainedStringPlan &plan) {
  for (cir::GlobalOp global : preparedModule.getOps<cir::GlobalOp>()) {
    if (!isRetainedStringName(global.getSymName()))
      continue;
    if (mlir::failed(checkRetainedStringDefinition(global)))
      return mlir::failure();
    if (mlir::SymbolTable::lookupSymbolIn(
            preparedModule, global.getSymName()) != global.getOperation())
      return global.emitError("retained string name must resolve uniquely");
    plan.literals.push_back({global, global.getSymNameAttr(), {}, {}});
  }
  if (plan.literals.empty())
    return mlir::success();
  // Native SymbolTable construction silently skips duplicate names. Prove
  // uniqueness in its flat scope before relying on its rename lookup asserts.
  llvm::StringSet<> reserved;
  for (mlir::Operation &operation : preparedModule.getBody()->getOperations())
    if (auto symbol = operation.getAttrOfType<mlir::StringAttr>(
            mlir::SymbolTable::getSymbolAttrName()))
      if (!reserved.insert(symbol.getValue()).second)
        return operation.emitError(
            "retained string renaming requires unique symbol names");
  if (mlir::failed(checkFlatArraySymbolScope(preparedModule)))
    return mlir::failure();

  for (auto &entry : plan.literals) {
    if (mlir::failed(checkArraySymbolMetadata(
            preparedModule, entry.oldName.getValue(), entry.global)))
      return mlir::failure();
    auto uses = mlir::SymbolTable::getSymbolUses(entry.global, preparedModule);
    if (!uses)
      return entry.global.emitError(
          "cannot enumerate all retained string uses");
    auto reference = mlir::FlatSymbolRefAttr::get(entry.oldName);
    for (const mlir::SymbolTable::SymbolUse &use : *uses) {
      auto address = mlir::dyn_cast<cir::GetGlobalOp>(use.getUser());
      if (!address || address->getNumOperands() != 0 ||
          address->getNumResults() != 1 || address->getNumRegions() != 0 ||
          address->getNumSuccessors() != 0 ||
          !mlir::isa<cir::PointerType>(address->getResult(0).getType()) ||
          use.getSymbolRef() != reference ||
          address.getNameAttr() != reference ||
          mlir::SymbolTable::lookupNearestSymbolFrom<cir::GlobalOp>(
              address, reference) != entry.global)
        return use.getUser()->emitError(
            "retained strings support only exact flat global addresses");
      // This checks flags/metadata, default/exact pointer type and every SSA
      // storage use. Unused addresses and definitions need no erasure proof.
      if (mlir::failed(checkArrayGetGlobal(address)))
        return mlir::failure();
      entry.addresses.push_back(address);
    }
    // Also reject candidate names hidden as nested reference components in
    // arbitrary attrs. Native per-symbol enumeration matches reference roots.
    auto attributes = preparedModule.walk([&](mlir::Operation *operation) {
      if (referencesArraySymbol(operation->getAttrDictionary(),
                                entry.oldName.getValue()) &&
          !llvm::is_contained(entry.addresses,
                              mlir::dyn_cast<cir::GetGlobalOp>(operation))) {
        operation->emitError(
            "retained string references must be checked global addresses");
        return mlir::WalkResult::interrupt();
      }
      return mlir::WalkResult::advance();
    });
    if (attributes.wasInterrupted())
      return mlir::failure();
  }

  // Include original source identities erased by earlier object preparation,
  // as well as every current symbol and every name selected in this plan.
  for (mlir::ModuleOp scope : {sourceModule, preparedModule})
    scope.walk([&](mlir::Operation *operation) {
      if (auto symbol = operation->getAttrOfType<mlir::StringAttr>(
              mlir::SymbolTable::getSymbolAttrName()))
        reserved.insert(symbol.getValue());
    });
  // This fixed family is disjoint from circc_record_ and
  // circc_array_storage_, the required support names, and v<digits>. It has
  // no leading underscore or language keywords, in any supported output mode.
  uint64_t next = 0;
  for (auto &entry : plan.literals) {
    for (;;) {
      if (next == std::numeric_limits<uint64_t>::max())
        return entry.global.emitError("retained string name space exhausted");
      std::string name = "circc_string_" + std::to_string(next++);
      if (reserved.insert(name).second) {
        entry.newName =
            mlir::StringAttr::get(preparedModule.getContext(), name);
        break;
      }
    }
  }
  return mlir::success();
}

mlir::LogicalResult applyRetainedStringNames(mlir::ModuleOp preparedModule,
                                             RetainedStringPlan &plan) {
  if (plan.literals.empty())
    return mlir::success();
  // Construct only after initializer copy expansion/erasures. Native rename
  // asserts both lookup identities and destination availability; check them
  // for the complete plan before changing any name. Do not use insert/uniquing
  // or manually replace the name property instead of native reference updates.
  mlir::SymbolTable symbols(preparedModule);
  for (auto &entry : plan.literals)
    if (entry.global.getSymNameAttr() != entry.oldName ||
        symbols.lookup(entry.oldName) != entry.global.getOperation() ||
        symbols.lookup(entry.newName))
      return entry.global.emitError(
          "retained string rename plan became invalid");
  for (auto &entry : plan.literals) {
    if (mlir::failed(
            symbols.rename(entry.global.getOperation(), entry.newName)))
      return entry.global.emitError(
          "could not rename every retained string use");
    entry.global.setLinkageAttr(cir::GlobalLinkageKindAttr::get(
        preparedModule.getContext(), cir::GlobalLinkageKind::InternalLinkage));
    // Retain constant/private visibility/dso_local/alignment and the original
    // initializer. Each surviving global remains one object; never pool bytes.
  }
  for (auto &entry : plan.literals) {
    if (symbols.lookup(entry.oldName) ||
        symbols.lookup(entry.newName) != entry.global.getOperation() ||
        !mlir::SymbolTable::symbolKnownUseEmpty(entry.oldName,
                                                preparedModule) ||
        mlir::failed(checkArraySymbolMetadata(
            preparedModule, entry.oldName.getValue(), entry.global)))
      return entry.global.emitError("old retained string references remain");
    auto references = preparedModule.walk([&](mlir::Operation *operation) {
      return referencesArraySymbol(operation->getAttrDictionary(),
                                   entry.oldName.getValue())
                 ? mlir::WalkResult::interrupt()
                 : mlir::WalkResult::advance();
    });
    if (references.wasInterrupted())
      return entry.global.emitError("old retained string attribute reference");
    auto reference = mlir::FlatSymbolRefAttr::get(entry.newName);
    for (cir::GetGlobalOp address : entry.addresses)
      if (address.getNameAttr() != reference ||
          mlir::SymbolTable::lookupNearestSymbolFrom<cir::GlobalOp>(
              address, reference) != entry.global)
        return address.emitError("retained string address identity changed");
  }
  return mlir::success();
}

mlir::TypedAttr zeroArrayInitializerElement(mlir::Type element) {
  if (mlir::isa<cir::IntType>(element))
    return cir::IntAttr::get(element, int64_t{0});
  if (mlir::isa<cir::BoolType>(element))
    return cir::BoolAttr::get(element.getContext(), false);
  return cir::FPAttr::getZero(element);
}

void storeArrayInitializerElement(mlir::OpBuilder &builder,
                                  mlir::Location location, mlir::Value base,
                                  mlir::Value index, mlir::Value value) {
  auto pointer =
      cir::PtrStrideOp::create(builder, location, base.getType(), base, index);
  cir::StoreOp::create(builder, location, value, pointer.getResult());
}

mlir::Value loadArrayInitializerIndex(mlir::OpBuilder &builder,
                                      mlir::Location location,
                                      mlir::Value slot) {
  return cir::LoadOp::create(builder, location, slot, /*isDeref=*/false,
                             /*is_volatile=*/false, /*is_nontemporal=*/false,
                             mlir::IntegerAttr{}, cir::SyncScopeKindAttr{},
                             cir::MemOrderAttr{}, /*invariant=*/false);
}

void expandArrayInitialization(const ArrayInitializationPlan::Copy &entry) {
  cir::CopyOp copy = entry.operation;
  mlir::OpBuilder builder(copy);
  mlir::Location location = copy.getLoc();
  cir::AllocaOp destination = entry.destination;
  auto array = mlir::cast<cir::ArrayType>(destination.getAllocaType());
  auto elementPointer = cir::PointerType::get(array.getElementType());
  auto base = cir::CastOp::create(builder, location, elementPointer,
                                  cir::CastKind::array_to_ptrdecay,
                                  destination.getAddr());
  auto indexType = cir::IntType::get(builder.getContext(), 64, false);
  if (entry.initializer.prefix)
    for (auto [offset, attribute] : llvm::enumerate(entry.initializer.prefix)) {
      auto index = cir::ConstantOp::create(
          builder, location,
          cir::IntAttr::get(indexType, static_cast<int64_t>(offset)));
      auto value = cir::ConstantOp::create(
          builder, location, mlir::cast<mlir::TypedAttr>(attribute));
      storeArrayInitializerElement(builder, location, base, index, value);
    }
  uint64_t begin = entry.initializer.prefixSize();
  uint64_t suffix = entry.initializer.zeroSuffix;
  if (suffix != 0) {
    auto zero = cir::ConstantOp::create(
        builder, location, zeroArrayInitializerElement(array.getElementType()));
    constexpr uint64_t maxUnrolledZeroSuffix = 4;
    if (suffix <= maxUnrolledZeroSuffix) {
      for (uint64_t offset = begin; offset != array.getSize(); ++offset) {
        auto index = cir::ConstantOp::create(
            builder, location,
            cir::IntAttr::get(indexType, static_cast<int64_t>(offset)));
        storeArrayInitializerElement(builder, location, base, index, zero);
      }
    } else {
      auto index = cir::AllocaOp::create(
          builder, location, cir::PointerType::get(indexType),
          "circc_array_zero_index", builder.getI64IntegerAttr(8));
      index->setAttr("init", builder.getUnitAttr());
      auto start = cir::ConstantOp::create(
          builder, location,
          cir::IntAttr::get(indexType, static_cast<int64_t>(begin)));
      auto end = cir::ConstantOp::create(
          builder, location,
          cir::IntAttr::get(indexType, static_cast<int64_t>(array.getSize())));
      auto one = cir::ConstantOp::create(
          builder, location, cir::IntAttr::get(indexType, int64_t{1}));
      cir::StoreOp::create(builder, location, start, index.getAddr());
      cir::ForOp::create(
          builder, location,
          [&](mlir::OpBuilder &nested, mlir::Location loopLocation) {
            auto current = loadArrayInitializerIndex(nested, loopLocation,
                                                     index.getAddr());
            auto less = cir::CmpOp::create(nested, loopLocation,
                                           cir::CmpOpKind::lt, current, end);
            cir::ConditionOp::create(nested, loopLocation, less);
          },
          [&](mlir::OpBuilder &nested, mlir::Location loopLocation) {
            auto current = loadArrayInitializerIndex(nested, loopLocation,
                                                     index.getAddr());
            storeArrayInitializerElement(nested, loopLocation, base, current,
                                         zero);
            cir::YieldOp::create(nested, loopLocation);
          },
          [&](mlir::OpBuilder &nested, mlir::Location loopLocation) {
            auto current = loadArrayInitializerIndex(nested, loopLocation,
                                                     index.getAddr());
            auto next = cir::AddOp::create(nested, loopLocation, current, one);
            cir::StoreOp::create(nested, loopLocation, next, index.getAddr());
            cir::YieldOp::create(nested, loopLocation);
          });
    }
  }
  copy.erase();
}

} // namespace

namespace circc::detail {

bool isSupportedArrayStorageType(mlir::Type type) {
  return arrayStorageByteSize(type).has_value();
}

mlir::LogicalResult checkArrayMemberAddress(cir::GetMemberOp member) {
  if (mlir::failed(checkArrayMemberStorage(member)))
    return mlir::failure();
  return checkArrayStorageUsers(member.getResult());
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
  auto array = mlir::dyn_cast<cir::ArrayType>(global.getSymType());
  auto initialValue = global.getInitialValue();
  if (!array || !initialValue) {
    global.emitError("expected an initialized array global");
    return mlir::failure();
  }
  auto initializer = checkArrayInitializer(*initialValue, array, global);
  if (mlir::failed(initializer))
    return mlir::failure();
  std::string text;
  llvm::raw_string_ostream output(text);
  output << '{';
  if (initializer->prefixSize() == 0) {
    // Empty braces are not a C11/C17 initializer. Omitted elements, including
    // all-zero lists and #cir.zero, receive the element type's zero value.
    output << '0';
  } else {
    llvm::interleaveComma(initializer->prefix, output,
                          [&](mlir::Attribute attribute) {
                            printArrayInitializerElement(output, attribute);
                          });
  }
  output << '}';
  return mlir::Attribute(
      mlir::emitc::OpaqueAttr::get(builder.getContext(), text));
}

mlir::LogicalResult prepareArrays(mlir::ModuleOp preparedModule,
                                  mlir::ModuleOp sourceModule) {
  ArrayInitializationPlan initialization;
  RetainedStringPlan strings;
  if (mlir::failed(
          preflightArrayInitializers(preparedModule, initialization)) ||
      mlir::failed(
          preflightRetainedStrings(preparedModule, sourceModule, strings)))
    return mlir::failure();
  llvm::SmallVector<cir::GetElementOp> elements;
  // Validate the whole clone, including unused storage and unreachable blocks,
  // before array normalization. No invalid storage token may reach native
  // EmitC operations even if a later lowering stage would reject its user.
  auto result = preparedModule.walk([&](mlir::Operation *operation) {
    // These operations were completely checked, including all uses, by the
    // initializer preflight. Its copy edges are the only temporary exception
    // to A1's remaining array-storage-user rule.
    if (initialization.consumed.contains(operation))
      return mlir::WalkResult::advance();
    if (mlir::failed(checkArrayOperation(operation)))
      return mlir::WalkResult::interrupt();
    if (auto element = mlir::dyn_cast<cir::GetElementOp>(operation))
      elements.push_back(element);
    return mlir::WalkResult::advance();
  });
  if (result.wasInterrupted())
    return mlir::failure();
  // No mutation occurs before both symbol plans and all array-use checks.
  // The stores and zero loops replace each copy in situ; only allocas may be
  // hoisted later. In particular a loop-body initializer executes per entry.
  for (const auto &entry : initialization.copies)
    expandArrayInitialization(entry);
  for (cir::GetGlobalOp address : initialization.addresses) {
    if (!address.getAddr().use_empty())
      return address.emitError("unconsumed array initializer address use");
    address.erase();
  }
  for (cir::GlobalOp global : initialization.backings) {
    if (!mlir::SymbolTable::symbolKnownUseEmpty(global, preparedModule))
      return global.emitError("unconsumed array backing symbol use");
    global.erase();
  }
  if (mlir::failed(applyRetainedStringNames(preparedModule, strings)))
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
  if (!strings.literals.empty() && mlir::failed(mlir::verify(preparedModule)))
    return mlir::failure();
  return mlir::success();
}

mlir::LogicalResult
lowerArrayStorageDeclarations(mlir::ModuleOp sourceModule,
                              mlir::OpBuilder &builder,
                              const clang::LangOptions &languageOptions) {
  llvm::DenseSet<mlir::Type> seen;
  llvm::SmallVector<cir::AllocaOp> representatives;
  auto result = sourceModule.walk([&](cir::AllocaOp alloca) {
    auto array = mlir::dyn_cast<cir::ArrayType>(alloca.getAllocaType());
    if (!array)
      return mlir::WalkResult::advance();
    if (mlir::failed(checkArrayAlloca(alloca)))
      return mlir::WalkResult::interrupt();
    if (needsAlignedArrayStorage(alloca) && seen.insert(array).second)
      representatives.push_back(alloca);
    return mlir::WalkResult::advance();
  });
  if (result.wasInterrupted())
    return mlir::failure();
  mlir::Operation *targetScope = builder.getInsertionBlock()->getParentOp();
  for (cir::AllocaOp alloca : representatives) {
    auto array = mlir::cast<cir::ArrayType>(alloca.getAllocaType());
    std::string name = alignedArrayStorageName(array);
    // Check both source symbols and declarations already emitted for records.
    // Names are injective in the supported element type and positive extent.
    mlir::Operation *collision = sourceModule.lookupSymbol(name);
    if (!collision)
      collision = mlir::SymbolTable::lookupSymbolIn(targetScope, name);
    if (collision) {
      auto diagnostic = alloca.emitError("generated array storage tag '");
      diagnostic << name << "' collides with another symbol or generated tag";
      diagnostic.attachNote(collision->getLoc()) << "conflicting declaration";
      return mlir::failure();
    }
  }
  for (cir::AllocaOp alloca : representatives) {
    auto array = mlir::cast<cir::ArrayType>(alloca.getAllocaType());
    auto type = convertArrayStorageType(array, alloca, builder);
    if (mlir::failed(type))
      return mlir::failure();
    auto declaration = mlir::emitc::ClassOp::create(
        builder, alloca.getLoc(), alignedArrayStorageName(array),
        /*final_specifier=*/false, mlir::emitc::ClassType::struct_);
    mlir::OpBuilder::InsertionGuard guard(builder);
    mlir::Block *body = builder.createBlock(&declaration.getBody());
    builder.setInsertionPointToStart(body);
    mlir::emitc::VerbatimOp::create(builder, alloca.getLoc(),
                                    arrayAlign16Specifier(languageOptions));
    mlir::emitc::FieldOp::create(builder, alloca.getLoc(),
                                 "circc_array_elements", *type,
                                 /*initial_value=*/mlir::Attribute{});
  }
  return mlir::success();
}

mlir::LogicalResult
lowerArrayGlobalAlignment(cir::GlobalOp global, mlir::OpBuilder &builder,
                          const clang::LangOptions &languageOptions) {
  auto array = mlir::dyn_cast<cir::ArrayType>(global.getSymType());
  if (!array)
    return global.emitError("expected array storage for array alignment");
  if (mlir::failed(checkArrayAlignment(global, array)))
    return mlir::failure();
  if (needsAlignedArrayStorage(global))
    mlir::emitc::VerbatimOp::create(builder, global.getLoc(),
                                    arrayAlign16Specifier(languageOptions));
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
    if (needsAlignedArrayStorage(alloca)) {
      auto array = mlir::cast<cir::ArrayType>(alloca.getAllocaType());
      auto wrapperType = mlir::emitc::OpaqueType::get(
          builder.getContext(), "struct " + alignedArrayStorageName(array));
      auto object = mlir::emitc::VariableOp::create(
          builder, alloca.getLoc(), mlir::emitc::LValueType::get(wrapperType),
          mlir::emitc::OpaqueAttr::get(builder.getContext(), ""));
      mlir::OperationState member(alloca.getLoc(),
                                  mlir::emitc::MemberOp::getOperationName());
      member.addOperands(object.getResult());
      member.addTypes(*type);
      member.addAttribute("member",
                          builder.getStringAttr("circc_array_elements"));
      // This is the same native ArrayType token as ordinary A1 storage.
      // The wrapper itself and its possible tail padding are never exposed.
      values[alloca.getAddr()] = builder.create(member)->getResult(0);
    } else {
      auto object = mlir::emitc::VariableOp::create(
          builder, alloca.getLoc(), *type,
          mlir::emitc::OpaqueAttr::get(builder.getContext(), ""));
      values[alloca.getAddr()] = object.getResult();
    }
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
    auto type = convertType(cast.getType(), cast, builder);
    if (mlir::failed(object) || mlir::failed(type))
      return mlir::failure();
    if (cast.getSrc().getDefiningOp<cir::GetMemberOp>()) {
      // checkArrayDecay checked this exact defining origin. RecordOps maps it
      // to a scalar first-element pointer without dereferencing the base.
      // This tag must never relax the native-object rule for other origins.
      if ((*object).getType() != *type) {
        cast.emitError(
            "checked array member decay requires its exact element pointer");
        return mlir::failure();
      }
      values[cast.getResult()] = *object;
      return mlir::success();
    }
    auto sourcePointer = mlir::cast<cir::PointerType>(cast.getSrc().getType());
    auto storageType =
        convertArrayStorageType(sourcePointer.getPointee(), cast, builder);
    if (mlir::failed(storageType))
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
