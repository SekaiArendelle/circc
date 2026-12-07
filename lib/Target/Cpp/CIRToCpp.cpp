#include "circc/Target/Cpp/CIRToCpp.h"

#include "ArrayLowering.h"
#include "CppLowering.h"
#include "PrepareCIR.h"
#include "RecordLowering.h"

#include "clang/Basic/IdentifierTable.h"
#include "clang/Basic/LangOptions.h"
#include "clang/CIR/Dialect/IR/CIRDialect.h"

#include "mlir/Dialect/ControlFlow/IR/ControlFlowOps.h"
#include "mlir/Dialect/EmitC/IR/EmitC.h"
#include "mlir/Dialect/LLVMIR/LLVMTypes.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/RegionGraphTraits.h"
#include "mlir/IR/SymbolTable.h"
#include "mlir/IR/Verifier.h"
#include "mlir/Interfaces/DataLayoutInterfaces.h"
#include "mlir/Support/LLVM.h"
#include "mlir/Target/Cpp/CppEmitter.h"

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/TargetParser/Triple.h"

#include <string>
#include <utility>
#include <vector>

namespace {

using circc::detail::convertType;
using circc::detail::lookup;
using circc::detail::naturalAlignment;

bool isSourceIdentifier(llvm::StringRef name,
                        clang::IdentifierTable &identifiers,
                        const clang::LangOptions &languageOptions) {
  // C11/C17 output includes stdbool.h, whose macros also occupy these names.
  if (!languageOptions.CPlusPlus && !languageOptions.C23 &&
      (name == "bool" || name == "true" || name == "false" ||
       name == "__bool_true_false_are_defined"))
    return false;
  if (name.empty() || !(llvm::isAlpha(name.front()) || name.front() == '_'))
    return false;
  if (!llvm::all_of(name.drop_front(), [](char character) {
        return llvm::isAlnum(character) || character == '_';
      }))
    return false;
  return identifiers.get(name).getTokenID() == clang::tok::identifier;
}

mlir::LogicalResult checkInputLayout(mlir::ModuleOp sourceModule) {
  // Preparation detaches its clone from any ancestor layout scopes. Require
  // a self-contained input rather than silently changing inherited indices
  // or scalar layout when that clone is created.
  for (mlir::Operation *ancestor = sourceModule->getParentOp(); ancestor;
       ancestor = ancestor->getParentOp()) {
    mlir::DataLayoutSpecInterface specification;
    if (auto ancestorModule = mlir::dyn_cast<mlir::ModuleOp>(ancestor))
      specification = ancestorModule.getDataLayoutSpec();
    else if (auto scope = mlir::dyn_cast<mlir::DataLayoutOpInterface>(ancestor))
      specification = scope.getDataLayoutSpec();
    if (specification)
      return sourceModule.emitError("inherited data layouts are not supported");
  }
  if (mlir::Attribute attribute = sourceModule->getAttr("dlti.dl_spec");
      attribute && !mlir::isa<mlir::DataLayoutSpecInterface>(attribute))
    return sourceModule.emitError(
        "input data layout must be a DLTI specification");
  // ModuleOp discovers layout specifications by interface, not attribute name.
  auto specification = sourceModule.getDataLayoutSpec();
  if (!specification)
    return mlir::success();
  mlir::DataLayout layout(sourceModule);
  for (mlir::DataLayoutEntryInterface entry : specification.getEntries()) {
    auto type = llvm::dyn_cast_if_present<mlir::Type>(entry.getKey());
    if (!type)
      continue;
    // CIR's pinned scalar/pointer layout methods ignore custom entries. Check
    // the builtin/LLVM storage types used by its LLVM lowering instead.
    if (type.getDialect().getNamespace() == "cir")
      return sourceModule.emitError("direct CIR type layout overrides are not "
                                    "supported");
    if (auto pointer = mlir::dyn_cast<mlir::LLVM::LLVMPointerType>(type);
        pointer && pointer.getAddressSpace() == 0 &&
        (layout.getTypeIndexBitwidth(type) != std::optional<uint64_t>(64) ||
         layout.getTypeSize(type).getFixedValue() != 8 ||
         layout.getTypeABIAlignment(type) != 8))
      return sourceModule.emitError(
          "only flat 64-bit pointers and indices with "
          "natural alignment are supported");
  }
  mlir::Builder builder(sourceModule.getContext());
  std::pair<mlir::Type, uint64_t> scalarTypes[] = {
      {builder.getI1Type(), 1},  {builder.getI8Type(), 1},
      {builder.getI16Type(), 2}, {builder.getI32Type(), 4},
      {builder.getI64Type(), 8}, {builder.getF32Type(), 4},
      {builder.getF64Type(), 8}};
  for (auto [type, expected] : scalarTypes)
    if (layout.getTypeSize(type).getFixedValue() != expected ||
        layout.getTypeABIAlignment(type) != expected)
      return sourceModule.emitError("input data layout conflicts with the "
                                    "conventional scalar/pointer64 profile: ")
             << type;
  return mlir::success();
}

bool hasUnsupportedScalarAttributes(std::optional<mlir::ArrayAttr> attributes,
                                    mlir::TypeRange types) {
  if (!attributes)
    return false;
  if (attributes->size() != types.size())
    return true;
  for (auto [index, attribute] : llvm::enumerate(*attributes)) {
    auto dictionary = mlir::dyn_cast<mlir::DictionaryAttr>(attribute);
    if (!dictionary)
      return true;
    for (mlir::NamedAttribute entry : dictionary) {
      // These are valid-input facts, not an ABI representation or an operation
      // to reproduce. Omitting them permits fewer compiler assumptions.
      llvm::StringRef name = entry.getName().getValue();
      if (name == "llvm.noundef") {
        if (!mlir::isa<mlir::UnitAttr>(entry.getValue()))
          return true;
        continue;
      }
      if (!mlir::isa<cir::PointerType>(types[index]))
        return true;
      if (name == "llvm.nonnull") {
        if (!mlir::isa<mlir::UnitAttr>(entry.getValue()))
          return true;
        continue;
      }
      if (name != "llvm.align" && name != "llvm.dereferenceable" &&
          name != "llvm.dereferenceable_or_null")
        return true;
      auto integer = mlir::dyn_cast<mlir::IntegerAttr>(entry.getValue());
      if (!integer || !integer.getType().isInteger(64) ||
          integer.getValue().isNegative())
        return true;
      if (name == "llvm.align" && !integer.getValue().isPowerOf2())
        return true;
    }
  }
  return false;
}

bool hasUnsupportedFunctionInfo(cir::FuncOp function) {
  mlir::Attribute information = function.getFuncInfoAttr();
  if (!information)
    return false;
  auto constructor = mlir::dyn_cast<cir::CXXCtorAttr>(information);
  auto type = function.getFunctionType();
  if (!constructor || constructor.getCtorKind() != cir::CtorKind::Custom ||
      !mlir::isa<cir::StructType>(constructor.getType()) ||
      !circc::detail::isSupportedStorageType(constructor.getType()) ||
      !type.hasVoidReturn() || type.getInputs().empty())
    return true;
  auto object = mlir::dyn_cast<cir::PointerType>(type.getInputs().front());
  return !object || object.getAddrSpace() ||
         object.getPointee() != constructor.getType();
}

void createInclude(mlir::OpBuilder &builder, mlir::Location location,
                   llvm::StringRef name) {
  mlir::OperationState state(location,
                             mlir::emitc::IncludeOp::getOperationName());
  state.addAttribute("include", builder.getStringAttr(name));
  state.addAttribute("is_standard_include", builder.getUnitAttr());
  builder.create(state);
}

mlir::FailureOr<mlir::Value>
getLValue(mlir::Value address, mlir::Operation *context,
          mlir::OpBuilder &builder,
          const llvm::DenseMap<mlir::Value, mlir::Value> &values,
          const llvm::DenseMap<mlir::Value, mlir::Value> &addressedObjects) {
  if (auto found = addressedObjects.find(address);
      found != addressedObjects.end())
    return found->second;
  auto mapped = lookup(address, context, values);
  if (mlir::failed(mapped))
    return mlir::failure();
  if (mlir::isa<mlir::emitc::LValueType>((*mapped).getType()))
    return *mapped;

  auto pointer = mlir::dyn_cast<mlir::emitc::PointerType>((*mapped).getType());
  if (!pointer) {
    context->emitError("memory address did not lower to an EmitC pointer or "
                       "lvalue");
    return mlir::failure();
  }
  // Keep the always-inline dereference inside an expression so it is emitted
  // only at its use.
  auto lvalueType = mlir::emitc::LValueType::get(pointer.getPointee());
  auto expression = mlir::emitc::ExpressionOp::create(
      builder, context->getLoc(), lvalueType, mlir::ValueRange{*mapped});
  mlir::OpBuilder::InsertionGuard guard(builder);
  mlir::Block &body = expression.createBody();
  builder.setInsertionPointToStart(&body);
  auto dereference = mlir::emitc::DereferenceOp::create(
      builder, context->getLoc(), lvalueType, body.getArgument(0));
  mlir::emitc::YieldOp::create(builder, context->getLoc(),
                               dereference.getResult());
  return expression.getResult();
}

// targetType must be the converted type of the source constant. Opaque
// expressions must work as both global initializers and local literals.
mlir::FailureOr<mlir::Attribute>
convertConstantAttribute(mlir::Attribute attribute, mlir::Type targetType,
                         mlir::Operation *context, mlir::OpBuilder &builder,
                         llvm::StringRef description) {
  if (auto integer = mlir::dyn_cast<cir::IntAttr>(attribute)) {
    // EmitC's unsuffixed decimal tokens cannot represent the positive magnitude
    // of INT64_MIN or unsigned values above INT64_MAX in strict C/C++.
    if (integer.getBitWidth() == 64) {
      if (integer.isSigned() && integer.getValue().isMinSignedValue())
        return mlir::Attribute(mlir::emitc::OpaqueAttr::get(
            builder.getContext(), "(-9223372036854775807LL - 1LL)"));
      if (integer.isUnsigned() && integer.getValue().isNegative())
        return mlir::Attribute(mlir::emitc::OpaqueAttr::get(
            builder.getContext(), llvm::utostr(integer.getUInt()) + "ULL"));
    }
    return mlir::Attribute(
        mlir::IntegerAttr::get(targetType, integer.getValue()));
  }
  if (auto boolean = mlir::dyn_cast<cir::BoolAttr>(attribute))
    return mlir::Attribute(builder.getBoolAttr(boolean.getValue()));
  if (auto floating = mlir::dyn_cast<cir::FPAttr>(attribute)) {
    if (!floating.getValue().isFinite()) {
      context->emitError() << "non-finite floating-point " << description
                           << "s are not yet supported";
      return mlir::failure();
    }
    return mlir::Attribute(
        mlir::FloatAttr::get(targetType, floating.getValue()));
  }
  if (auto pointer = mlir::dyn_cast<cir::ConstPtrAttr>(attribute);
      pointer && pointer.isNullValue())
    return mlir::Attribute(
        mlir::emitc::OpaqueAttr::get(builder.getContext(), "NULL"));
  context->emitError() << "unsupported CIR " << description
                       << " for C++ translation";
  return mlir::failure();
}

mlir::LogicalResult
lowerConstant(cir::ConstantOp constant, mlir::OpBuilder &builder,
              llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  auto type = convertType(constant.getType(), constant, builder);
  if (mlir::failed(type))
    return mlir::failure();
  auto value = convertConstantAttribute(constant.getValue(), *type, constant,
                                        builder, "constant");
  if (mlir::failed(value))
    return mlir::failure();

  mlir::OperationState state(constant.getLoc(),
                             mlir::emitc::ConstantOp::getOperationName());
  state.addTypes(*type);
  if (auto opaque = mlir::dyn_cast<mlir::emitc::OpaqueAttr>(*value)) {
    state.name = mlir::OperationName(mlir::emitc::LiteralOp::getOperationName(),
                                     builder.getContext());
    state.addAttribute("value", builder.getStringAttr(opaque.getValue()));
  } else {
    state.addAttribute("value", *value);
  }
  mlir::Operation *lowered = builder.create(state);
  values[constant.getResult()] = lowered->getResult(0);
  return mlir::success();
}

mlir::LogicalResult
lowerAlloca(cir::AllocaOp alloca, mlir::OpBuilder &builder,
            llvm::DenseMap<mlir::Value, mlir::Value> &values,
            llvm::DenseMap<mlir::Value, mlir::Value> &addressedObjects) {
  if (alloca.isDynamic() || alloca.getConstant() ||
      alloca.getCleanupDestSlot() || alloca.getAnnotations())
    return alloca.emitError("dynamic, const, cleanup, and annotated allocas "
                            "are not yet supported");
  auto valueType = convertType(alloca.getAllocaType(), alloca, builder);
  if (mlir::failed(valueType))
    return mlir::failure();
  uint64_t alignment = naturalAlignment(alloca.getAllocaType());
  if (alignment == 0 || alloca.getAlignment() > alignment)
    return alloca.emitError("over-aligned allocas are not representable by "
                            "the current EmitC lowering");

  mlir::OperationState state(alloca.getLoc(),
                             mlir::emitc::VariableOp::getOperationName());
  state.addTypes(mlir::emitc::LValueType::get(*valueType));
  state.addAttribute("value",
                     mlir::emitc::OpaqueAttr::get(builder.getContext(), ""));
  mlir::Operation *lowered = builder.create(state);
  mlir::Value localObject = lowered->getResult(0);
  addressedObjects[alloca.getAddr()] = localObject;

  mlir::OperationState addressState(
      alloca.getLoc(), mlir::emitc::AddressOfOp::getOperationName());
  addressState.addOperands(localObject);
  addressState.addTypes(mlir::emitc::PointerType::get(*valueType));
  values[alloca.getAddr()] = builder.create(addressState)->getResult(0);
  return mlir::success();
}

mlir::LogicalResult
lowerGetGlobal(cir::GetGlobalOp getGlobal, mlir::OpBuilder &builder,
               llvm::DenseMap<mlir::Value, mlir::Value> &values,
               llvm::DenseMap<mlir::Value, mlir::Value> &addressedObjects) {
  if (getGlobal.getTls() || getGlobal.getStaticLocal())
    return getGlobal.emitError("thread-local and guarded static global "
                               "addresses are not yet supported");
  auto global = mlir::SymbolTable::lookupNearestSymbolFrom<cir::GlobalOp>(
      getGlobal, getGlobal.getNameAttr());
  if (!global)
    return getGlobal.emitError("function addresses are not yet supported");
  auto type = convertType(getGlobal.getAddr().getType(), getGlobal, builder);
  if (mlir::failed(type))
    return mlir::failure();
  auto pointer = mlir::cast<mlir::emitc::PointerType>(*type);
  mlir::OperationState state(getGlobal.getLoc(),
                             mlir::emitc::GetGlobalOp::getOperationName());
  state.addAttribute("name", getGlobal.getNameAttr());
  state.addTypes(mlir::emitc::LValueType::get(pointer.getPointee()));
  mlir::Value object = builder.create(state)->getResult(0);
  addressedObjects[getGlobal.getAddr()] = object;

  mlir::OperationState addressState(
      getGlobal.getLoc(), mlir::emitc::AddressOfOp::getOperationName());
  addressState.addOperands(object);
  addressState.addTypes(*type);
  mlir::Value address = builder.create(addressState)->getResult(0);
  values[getGlobal.getAddr()] = address;
  return mlir::success();
}

mlir::LogicalResult
lowerLoad(cir::LoadOp load, mlir::OpBuilder &builder,
          llvm::DenseMap<mlir::Value, mlir::Value> &values,
          const llvm::DenseMap<mlir::Value, mlir::Value> &addressedObjects) {
  if (load.getIsVolatile() || load.getIsNontemporal() ||
      (load.getAlignment() &&
       *load.getAlignment() < naturalAlignment(load.getType())) ||
      load.getSyncScope() || load.getMemOrder() || load.getInvariant())
    return load.emitError("specialized loads are not yet supported");
  auto lvalue =
      getLValue(load.getAddr(), load, builder, values, addressedObjects);
  auto type = convertType(load.getType(), load, builder);
  if (mlir::failed(lvalue) || mlir::failed(type))
    return mlir::failure();

  mlir::OperationState state(load.getLoc(),
                             mlir::emitc::LoadOp::getOperationName());
  state.addOperands(*lvalue);
  state.addTypes(*type);
  mlir::Operation *lowered = builder.create(state);
  values[load.getResult()] = lowered->getResult(0);
  return mlir::success();
}

mlir::LogicalResult
lowerStore(cir::StoreOp store, mlir::OpBuilder &builder,
           const llvm::DenseMap<mlir::Value, mlir::Value> &values,
           const llvm::DenseMap<mlir::Value, mlir::Value> &addressedObjects) {
  if (store.getIsVolatile() || store.getIsNontemporal() ||
      (store.getAlignment() &&
       *store.getAlignment() < naturalAlignment(store.getValue().getType())) ||
      store.getSyncScope() || store.getMemOrder())
    return store.emitError("specialized stores are not yet supported");
  auto value = lookup(store.getValue(), store, values);
  auto lvalue =
      getLValue(store.getAddr(), store, builder, values, addressedObjects);
  if (mlir::failed(value) || mlir::failed(lvalue))
    return mlir::failure();

  mlir::OperationState state(store.getLoc(),
                             mlir::emitc::AssignOp::getOperationName());
  state.addOperands({*lvalue, *value});
  builder.create(state);
  return mlir::success();
}

mlir::LogicalResult
lowerCall(cir::CallOp call, mlir::OpBuilder &builder,
          llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  if (call.isIndirect())
    return call.emitError("indirect calls are not yet supported");
  if (call.getMusttail() || call.getNothrow() ||
      call.getSideEffect() != cir::SideEffect::All ||
      hasUnsupportedScalarAttributes(call.getArgAttrs(),
                                     call.getArgOperands().getTypes()) ||
      hasUnsupportedScalarAttributes(call.getResAttrs(), call.getResultTypes()))
    return call.emitError("call has attributes that are not yet supported");

  mlir::OperationState state(call.getLoc(),
                             mlir::emitc::CallOp::getOperationName());
  state.addAttribute("callee", call.getCalleeAttr());
  for (mlir::Value argument : call.getArgOperands()) {
    auto value = lookup(argument, call, values);
    if (mlir::failed(value))
      return mlir::failure();
    state.addOperands(*value);
  }
  for (mlir::Type result : call.getResultTypes()) {
    auto type = convertType(result, call, builder);
    if (mlir::failed(type))
      return mlir::failure();
    state.addTypes(*type);
  }
  mlir::Operation *lowered = builder.create(state);
  for (auto [source, target] :
       llvm::zip_equal(call.getResults(), lowered->getResults()))
    values[source] = target;
  return mlir::success();
}

mlir::LogicalResult
lowerBranchOperands(mlir::OperandRange operands, mlir::Operation *branch,
                    mlir::OpBuilder &builder,
                    const llvm::DenseMap<mlir::Value, mlir::Value> &values,
                    llvm::SmallVectorImpl<mlir::Value> &converted) {
  // The C++ emitter assigns successor arguments sequentially. Snapshot every
  // incoming value first to preserve parallel copies on loop backedges.
  for (mlir::Value operand : operands) {
    auto value = lookup(operand, branch, values);
    if (mlir::failed(value))
      return mlir::failure();
    if (mlir::isa<mlir::emitc::OpaqueType>((*value).getType())) {
      // A C struct cannot be cast, even to its own type. Materialize an
      // assignment and load instead, retaining the parallel-copy snapshot.
      auto temporary = mlir::emitc::VariableOp::create(
          builder, branch->getLoc(),
          mlir::emitc::LValueType::get((*value).getType()),
          mlir::emitc::OpaqueAttr::get(builder.getContext(), ""));
      mlir::emitc::AssignOp::create(builder, branch->getLoc(), temporary,
                                    *value);
      auto snapshot = mlir::emitc::LoadOp::create(
          builder, branch->getLoc(), (*value).getType(), temporary);
      converted.push_back(snapshot.getResult());
      continue;
    }
    mlir::OperationState state(branch->getLoc(),
                               mlir::emitc::CastOp::getOperationName());
    state.addOperands(*value);
    state.addTypes((*value).getType());
    converted.push_back(builder.create(state)->getResult(0));
  }
  return mlir::success();
}

mlir::LogicalResult
lowerReturn(cir::ReturnOp returnOp, mlir::OpBuilder &builder,
            const llvm::DenseMap<mlir::Value, mlir::Value> &values) {
  mlir::OperationState state(returnOp.getLoc(),
                             mlir::emitc::ReturnOp::getOperationName());
  if (returnOp.hasOperand()) {
    auto value = lookup(returnOp.getOperand(0), returnOp, values);
    if (mlir::failed(value))
      return mlir::failure();
    state.addOperands(*value);
  }
  builder.create(state);
  return mlir::success();
}

mlir::LogicalResult lowerGlobal(cir::GlobalOp global, mlir::OpBuilder &builder,
                                clang::IdentifierTable &identifiers,
                                const clang::LangOptions &languageOptions) {
  if (!isSourceIdentifier(global.getSymName(), identifiers, languageOptions))
    return global.emitError(languageOptions.CPlusPlus
                                ? "global name is not a valid C++ identifier"
                                : "global name is not a valid C identifier");
  bool internal =
      global.getLinkage() == cir::GlobalLinkageKind::InternalLinkage;
  if (!internal &&
      global.getLinkage() != cir::GlobalLinkageKind::ExternalLinkage)
    return global.emitError(
        "only external and internal global linkage is supported");
  if (internal && global.isDeclaration())
    return global.emitError(
        "internal global declarations are not yet supported");
  // As with functions, the toolchain recompiling the emitted source selects DSO
  // binding, so accept dso_local without reproducing it.
  if (global.getGlobalVisibility() != cir::VisibilityKind::Default ||
      global.getComdat() || global.getAddrSpace() || global.getTlsModel() ||
      global.getDynTlsRefs() || global.getStaticLocalGuard() ||
      global.getSection() || global.getAnnotations() || global.getAliasee())
    return global.emitError(
        "global has visibility, ABI, or metadata attributes "
        "that are not yet supported");
  // MLIR symbol visibility controls IR lookup, not C++ linkage. Accept the
  // private visibility commonly attached to CIR globals.
  if (global.getSymVisibility() && *global.getSymVisibility() != "private")
    return global.emitError("unsupported global symbol visibility");
  if (!global.getCtorRegion().empty() || !global.getDtorRegion().empty())
    return global.emitError(
        "global constructors and destructors are not yet supported");
  uint64_t alignment = naturalAlignment(global.getSymType());
  // Arrays have a separate, explicitly represented align16 storage bridge.
  // Scalar/pointer/source-record admission retains its existing alignment rule.
  if (!mlir::isa<cir::ArrayType>(global.getSymType()) &&
      global.getAlignment() &&
      (alignment == 0 || *global.getAlignment() > alignment))
    return global.emitError("over-aligned globals are not representable by "
                            "the current EmitC lowering");
  // EmitC emits const before the whole declaration, which qualifies the
  // pointee rather than the pointer object.
  if (global.getConstant() && mlir::isa<cir::PointerType>(global.getSymType()))
    return global.emitError("constant pointer globals are not yet supported");

  auto type = mlir::isa<cir::ArrayType>(global.getSymType())
                  ? circc::detail::convertArrayStorageType(global.getSymType(),
                                                           global, builder)
                  : convertType(global.getSymType(), global, builder);
  if (mlir::failed(type))
    return mlir::failure();

  mlir::OperationState state(global.getLoc(),
                             mlir::emitc::GlobalOp::getOperationName());
  state.addAttribute("type", mlir::TypeAttr::get(*type));
  state.addAttribute(mlir::SymbolTable::getSymbolAttrName(),
                     global.getSymNameAttr());
  if (internal)
    state.addAttribute("static_specifier", builder.getUnitAttr());
  // Namespace-scope const definitions need extern to retain external linkage.
  if (!internal && (global.isDeclaration() || global.getConstant()))
    state.addAttribute("extern_specifier", builder.getUnitAttr());
  if (global.getConstant())
    state.addAttribute("const_specifier", builder.getUnitAttr());
  if (auto initialValue = global.getInitialValue()) {
    auto converted =
        mlir::isa<cir::ArrayType>(global.getSymType())
            ? circc::detail::convertArrayGlobalInitializer(global, builder)
            : convertConstantAttribute(*initialValue, *type, global, builder,
                                       "global initializer");
    if (mlir::failed(converted))
      return mlir::failure();
    state.addAttribute("initial_value", *converted);
  }
  if (mlir::isa<cir::ArrayType>(global.getSymType()) &&
      mlir::failed(circc::detail::lowerArrayGlobalAlignment(global, builder,
                                                            languageOptions)))
    return mlir::failure();
  builder.create(state);
  return mlir::success();
}

mlir::LogicalResult
lowerOperation(mlir::Operation &operation, mlir::OpBuilder &builder,
               llvm::DenseMap<mlir::Value, mlir::Value> &values,
               llvm::DenseMap<mlir::Value, mlir::Value> &addressedObjects,
               const llvm::DenseMap<mlir::Block *, mlir::Block *> &blocks) {
  if (auto result =
          circc::detail::lowerArrayOperation(operation, builder, values))
    return *result;
  if (auto constant = mlir::dyn_cast<cir::ConstantOp>(operation))
    return lowerConstant(constant, builder, values);
  if (auto alloca = mlir::dyn_cast<cir::AllocaOp>(operation))
    return lowerAlloca(alloca, builder, values, addressedObjects);
  if (auto getGlobal = mlir::dyn_cast<cir::GetGlobalOp>(operation))
    return lowerGetGlobal(getGlobal, builder, values, addressedObjects);
  if (auto store = mlir::dyn_cast<cir::StoreOp>(operation))
    return lowerStore(store, builder, values, addressedObjects);
  if (auto load = mlir::dyn_cast<cir::LoadOp>(operation))
    return lowerLoad(load, builder, values, addressedObjects);
  if (auto call = mlir::dyn_cast<cir::CallOp>(operation))
    return lowerCall(call, builder, values);
  if (auto result =
          circc::detail::lowerRecordOperation(operation, builder, values))
    return *result;
  if (auto result =
          circc::detail::lowerScalarOperation(operation, builder, values))
    return *result;
  if (auto branch = mlir::dyn_cast<cir::BrOp>(operation)) {
    llvm::SmallVector<mlir::Value> operands;
    if (mlir::failed(lowerBranchOperands(branch.getDestOperands(), branch,
                                         builder, values, operands)))
      return mlir::failure();
    mlir::cf::BranchOp::create(builder, branch.getLoc(),
                               blocks.lookup(branch.getDest()), operands);
    return mlir::success();
  }
  if (auto branch = mlir::dyn_cast<cir::BrCondOp>(operation)) {
    auto condition = lookup(branch.getCond(), branch, values);
    llvm::SmallVector<mlir::Value> trueOperands, falseOperands;
    if (mlir::failed(condition) ||
        mlir::failed(lowerBranchOperands(branch.getDestOperandsTrue(), branch,
                                         builder, values, trueOperands)) ||
        mlir::failed(lowerBranchOperands(branch.getDestOperandsFalse(), branch,
                                         builder, values, falseOperands)))
      return mlir::failure();
    mlir::cf::CondBranchOp::create(
        builder, branch.getLoc(), *condition,
        blocks.lookup(branch.getDestTrue()), trueOperands,
        blocks.lookup(branch.getDestFalse()), falseOperands);
    return mlir::success();
  }
  if (auto returnOp = mlir::dyn_cast<cir::ReturnOp>(operation))
    return lowerReturn(returnOp, builder, values);
  return operation.emitError("unsupported operation for C++ translation");
}

mlir::LogicalResult lowerFunctionBody(cir::FuncOp function,
                                      mlir::emitc::FuncOp targetFunction,
                                      mlir::OpBuilder &builder) {
  mlir::OpBuilder::InsertionGuard guard(builder);
  llvm::DenseMap<mlir::Value, mlir::Value> values;
  llvm::DenseMap<mlir::Value, mlir::Value> addressedObjects;
  llvm::DenseMap<mlir::Block *, mlir::Block *> blocks;

  // Only reachable blocks have SSA dominance constraints. Omit unreachable
  // blocks, which may contain forward uses or cyclic SSA dependencies.
  llvm::ReversePostOrderTraversal<mlir::Block *> order(
      &function.getBody().front());
  llvm::SmallPtrSet<mlir::Block *, 16> reachable(order.begin(), order.end());
  // Preserve source layout for the emitted labels independently of the order
  // in which definitions are translated.
  for (mlir::Block &sourceBlock : function.getBody()) {
    if (!reachable.contains(&sourceBlock))
      continue;
    llvm::SmallVector<mlir::Type> argumentTypes;
    llvm::SmallVector<mlir::Location> locations;
    for (mlir::BlockArgument argument : sourceBlock.getArguments()) {
      auto type = convertType(argument.getType(), function, builder);
      if (mlir::failed(type))
        return mlir::failure();
      argumentTypes.push_back(*type);
      locations.push_back(argument.getLoc());
    }
    mlir::Block *targetBlock = builder.createBlock(
        &targetFunction.getBody(), {}, argumentTypes, locations);
    blocks[&sourceBlock] = targetBlock;
    for (auto [source, target] : llvm::zip_equal(sourceBlock.getArguments(),
                                                 targetBlock->getArguments()))
      values[source] = target;
  }

  // In verified reachable CFGs, operation results dominate their uses. Reverse
  // postorder visits those definitions first; loop-carried values are already
  // mapped through block arguments.
  for (mlir::Block *sourceBlock : order) {
    builder.setInsertionPointToEnd(blocks.lookup(sourceBlock));
    for (mlir::Operation &operation : *sourceBlock)
      if (mlir::failed(lowerOperation(operation, builder, values,
                                      addressedObjects, blocks)))
        return mlir::failure();
  }
  return mlir::success();
}

mlir::LogicalResult lowerFunction(cir::FuncOp function,
                                  mlir::OpBuilder &builder,
                                  clang::IdentifierTable &identifiers,
                                  const clang::LangOptions &languageOptions) {
  cir::FuncType sourceType = function.getFunctionType();
  if (!isSourceIdentifier(function.getSymName(), identifiers, languageOptions))
    return function.emitError(
        languageOptions.CPlusPlus
            ? "function name is not a valid C++ identifier"
            : "function name is not a valid C identifier");
  if (sourceType.isVarArg() || function.getNoProto())
    return function.emitError("variadic and no-prototype functions are not "
                              "yet supported");
  if (function.getCallingConv() != cir::CallingConv::C)
    return function.emitError("only the C calling convention is supported");
  bool internal =
      function.getLinkage() == cir::GlobalLinkageKind::InternalLinkage;
  if (!internal &&
      function.getLinkage() != cir::GlobalLinkageKind::ExternalLinkage)
    return function.emitError(
        "only external and internal function linkage is supported");
  if (internal && function.getSymName() == "main")
    return function.emitError("main cannot have internal linkage");
  if (internal && (!function.getSymVisibility() ||
                   *function.getSymVisibility() != "private"))
    return function.emitError(
        "internal functions require private symbol visibility");
  if (function.getGlobalVisibility() != cir::VisibilityKind::Default ||
      (!internal && function.getSymVisibility() &&
       !(function.isDeclaration() &&
         *function.getSymVisibility() == "private")) ||
      function.getComdat() ||
      hasUnsupportedScalarAttributes(function.getArgAttrs(),
                                     sourceType.getInputs()) ||
      hasUnsupportedScalarAttributes(function.getResAttrs(),
                                     sourceType.getReturnTypes()) ||
      function.getSideEffect() || function.getGlobalCtorPriority() ||
      function.getGlobalDtorPriority() || hasUnsupportedFunctionInfo(function))
    return function.emitError("function has visibility, ABI, or metadata "
                              "attributes that are not yet supported");
  if (function.getBuiltin() || function.getCoroutine() ||
      function.getLambda() || function.getAliasee() ||
      function.getPersonality() || function.getAnnotations())
    return function.emitError("function has attributes that are not yet "
                              "supported");

  llvm::SmallVector<mlir::Type> inputs;
  for (mlir::Type input : sourceType.getInputs()) {
    auto converted = convertType(input, function, builder);
    if (mlir::failed(converted))
      return mlir::failure();
    inputs.push_back(*converted);
  }
  llvm::SmallVector<mlir::Type> results;
  if (!sourceType.hasVoidReturn()) {
    auto converted = convertType(sourceType.getReturnType(), function, builder);
    if (mlir::failed(converted))
      return mlir::failure();
    results.push_back(*converted);
  }

  mlir::OperationState state(function.getLoc(),
                             mlir::emitc::FuncOp::getOperationName());
  state.addAttribute(mlir::SymbolTable::getSymbolAttrName(),
                     builder.getStringAttr(function.getSymName()));
  state.addAttribute(
      "function_type",
      mlir::TypeAttr::get(builder.getFunctionType(inputs, results)));
  if (internal) {
    state.addAttribute(mlir::SymbolTable::getVisibilityAttrName(),
                       function.getSymVisibilityAttr());
    state.addAttribute("specifiers", builder.getStrArrayAttr({"static"}));
  }
  state.addRegion();
  auto targetFunction = mlir::cast<mlir::emitc::FuncOp>(builder.create(state));
  if (function.isDeclaration())
    return mlir::success();

  return lowerFunctionBody(function, targetFunction, builder);
}

mlir::FailureOr<mlir::OwningOpRef<mlir::ModuleOp>>
lowerToEmitC(mlir::ModuleOp sourceModule, clang::LangStandard::Kind standard) {
  switch (standard) {
  case clang::LangStandard::lang_c11:
  case clang::LangStandard::lang_c17:
  case clang::LangStandard::lang_c23:
  case clang::LangStandard::lang_cxx11:
  case clang::LangStandard::lang_cxx14:
  case clang::LangStandard::lang_cxx17:
  case clang::LangStandard::lang_cxx20:
  case clang::LangStandard::lang_cxx23:
  case clang::LangStandard::lang_cxx26:
    break;
  default:
    sourceModule.emitError("unsupported output language standard");
    return mlir::failure();
  }

  if (mlir::failed(checkInputLayout(sourceModule)))
    return mlir::failure();
  auto prepared = circc::prepareCIR(sourceModule);
  if (mlir::failed(prepared))
    return mlir::failure();
  sourceModule = **prepared;

  // EmitC numbers locals independently in each function as v1, v2, etc. A
  // local can shadow a source global or callee even in its own initializer.
  for (mlir::Operation &operation : sourceModule.getBody()->getOperations()) {
    auto symbol = operation.getAttrOfType<mlir::StringAttr>(
        mlir::SymbolTable::getSymbolAttrName());
    if (!symbol)
      continue;
    llvm::StringRef name = symbol.getValue();
    if (name.consume_front("v") && !name.empty() &&
        llvm::all_of(name,
                     [](char character) { return llvm::isDigit(character); })) {
      operation.emitError("source symbol '")
          << symbol.getValue() << "' conflicts with generated local names";
      return mlir::failure();
    }
  }

  clang::LangOptions languageOptions;
  std::vector<std::string> includes;
  clang::Language language =
      clang::LangStandard::getLangStandardForKind(standard).getLanguage();
  clang::LangOptions::setLangDefaults(languageOptions, language, llvm::Triple(),
                                      includes, standard);
  languageOptions.CXXOperatorNames = languageOptions.CPlusPlus;
  clang::IdentifierTable identifiers(languageOptions);
  mlir::OpBuilder builder(sourceModule.getContext());
  sourceModule.getContext()->getOrLoadDialect<mlir::cf::ControlFlowDialect>();
  mlir::OwningOpRef<mlir::ModuleOp> targetModule =
      mlir::ModuleOp::create(sourceModule.getLoc());
  builder.setInsertionPointToStart(targetModule->getBody());
  createInclude(builder, sourceModule.getLoc(), "stdint.h");
  if (!languageOptions.CPlusPlus && !languageOptions.C23)
    createInclude(builder, sourceModule.getLoc(), "stdbool.h");
  bool usesNull = false, usesMembers = false, usesCopies = false;
  sourceModule.walk([&](mlir::Operation *operation) {
    usesMembers |= mlir::isa<cir::GetMemberOp>(operation);
    usesCopies |= mlir::isa<cir::CopyOp>(operation);
    for (mlir::NamedAttribute attribute : operation->getAttrs())
      if (auto pointer =
              mlir::dyn_cast<cir::ConstPtrAttr>(attribute.getValue());
          pointer && pointer.isNullValue())
        usesNull = true;
  });
  if (usesNull || usesMembers)
    createInclude(builder, sourceModule.getLoc(), "stddef.h");
  if (usesCopies)
    createInclude(builder, sourceModule.getLoc(), "string.h");
  bool usesStddef = usesNull || usesMembers;
  std::pair<llvm::StringRef, bool> supportNames[] = {
      {"NULL", usesStddef || usesCopies},
      {"offsetof", usesStddef},
      {"size_t", usesStddef || usesCopies},
      {"ptrdiff_t", usesStddef},
      {"wchar_t", usesStddef},
      {"max_align_t", usesStddef},
      {"nullptr_t", usesStddef && languageOptions.C23},
      {"unreachable", usesStddef && languageOptions.C23},
      {"memcpy", usesCopies},
      {"memmove", usesCopies},
      {"strcpy", usesCopies},
      {"strncpy", usesCopies},
      {"strcat", usesCopies},
      {"strncat", usesCopies},
      {"memcmp", usesCopies},
      {"strcmp", usesCopies},
      {"strcoll", usesCopies},
      {"strncmp", usesCopies},
      {"strxfrm", usesCopies},
      {"memchr", usesCopies},
      {"strchr", usesCopies},
      {"strcspn", usesCopies},
      {"strpbrk", usesCopies},
      {"strrchr", usesCopies},
      {"strspn", usesCopies},
      {"strstr", usesCopies},
      {"strtok", usesCopies},
      {"memset", usesCopies},
      {"strerror", usesCopies},
      {"strlen", usesCopies},
      {"memccpy", usesCopies},
      {"strdup", usesCopies},
      {"strndup", usesCopies},
      {"memset_explicit", usesCopies}};
  for (auto [name, used] : supportNames)
    if (used && sourceModule.lookupSymbol(name)) {
      sourceModule.emitError("source symbol '")
          << name << "' conflicts with required C runtime support";
      return mlir::failure();
    }
  builder.setInsertionPointToEnd(targetModule->getBody());
  if (mlir::failed(
          circc::detail::lowerRecordDeclarations(sourceModule, builder)) ||
      mlir::failed(circc::detail::lowerArrayStorageDeclarations(
          sourceModule, builder, languageOptions)))
    return mlir::failure();

  // Emit global declarations before functions that may reference them.
  for (auto global : sourceModule.getOps<cir::GlobalOp>())
    if (mlir::failed(
            lowerGlobal(global, builder, identifiers, languageOptions)))
      return mlir::failure();

  // EmitC's declaration emitter uses signature types for bodyless functions.
  // DeclareFuncOp instead uses block arguments and is only suitable for
  // definitions, so emit bodyless declarations here before any calls.
  for (auto function : sourceModule.getOps<cir::FuncOp>())
    if (function.isDeclaration() &&
        mlir::failed(
            lowerFunction(function, builder, identifiers, languageOptions)))
      return mlir::failure();

  // C++ requires declarations before calls, including forward and mutual calls.
  // DeclareFuncOp references the function emitted below without duplicating its
  // symbol in the EmitC module.
  llvm::SmallVector<mlir::FlatSymbolRefAttr> callees;
  for (auto function : sourceModule.getOps<cir::FuncOp>())
    for (mlir::Block &block : function.getBody())
      for (auto call : block.getOps<cir::CallOp>())
        if (auto callee = call.getCalleeAttr();
            callee && !llvm::is_contained(callees, callee))
          callees.push_back(callee);
  for (auto callee : callees) {
    auto function = sourceModule.lookupSymbol<cir::FuncOp>(callee.getValue());
    if (function && function.isDeclaration())
      continue;
    mlir::OperationState state(sourceModule.getLoc(),
                               mlir::emitc::DeclareFuncOp::getOperationName());
    state.addAttribute("sym_name", callee);
    builder.create(state);
  }

  for (mlir::Operation &operation : sourceModule.getBody()->getOperations()) {
    if (auto function = mlir::dyn_cast<cir::FuncOp>(operation)) {
      if (function.isDeclaration())
        continue;
      if (mlir::failed(
              lowerFunction(function, builder, identifiers, languageOptions)))
        return mlir::failure();
    } else if (mlir::isa<cir::GlobalOp>(operation))
      continue;
    else {
      operation.emitError(
          "unsupported top-level operation for C++ translation");
      return mlir::failure();
    }
  }

  if (mlir::failed(mlir::verify(*targetModule)))
    return mlir::failure();
  return std::move(targetModule);
}

} // namespace

mlir::LogicalResult circc::translateToCpp(mlir::ModuleOp sourceModule,
                                          llvm::raw_ostream &output,
                                          clang::LangStandard::Kind standard) {
  auto emitCModule = lowerToEmitC(sourceModule, standard);
  if (mlir::failed(emitCModule))
    return mlir::failure();
  bool hasMultipleBlocks =
      llvm::any_of((*emitCModule)->getOps<mlir::emitc::FuncOp>(),
                   [](mlir::emitc::FuncOp function) {
                     return function.getBody().getBlocks().size() > 1;
                   });
  return mlir::emitc::translateToCpp(**emitCModule, output, hasMultipleBlocks);
}
