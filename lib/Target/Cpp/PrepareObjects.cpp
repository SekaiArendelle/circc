#include "PrepareObjects.h"

#include "RecordLowering.h"

#include "clang/CIR/Dialect/IR/CIRDialect.h"

#include "mlir/IR/Dominance.h"
#include "mlir/IR/SymbolTable.h"

#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringRef.h"
#include "llvm/Support/MathExtras.h"

#include <cstdint>
#include <utility>

namespace {

bool hasOnlyAttributes(mlir::Operation *operation,
                       llvm::ArrayRef<llvm::StringRef> names) {
  return llvm::all_of(
      operation->getAttrs(), [names](mlir::NamedAttribute attr) {
        return llvm::is_contained(names, attr.getName().getValue());
      });
}

// Reference parameters bind an incoming pointer once. This is deliberately
// separate from literal folding and from promotion of ordinary mutable locals.
void foldReferenceParameter(cir::AllocaOp alloca, cir::FuncOp function,
                            mlir::DominanceInfo &dominance) {
  auto type = mlir::dyn_cast<cir::PointerType>(alloca.getAllocaType());
  if (!type || alloca.isDynamic() || !alloca.getInit() ||
      !alloca.getConstant() ||
      alloca->getParentOfType<cir::FuncOp>() != function ||
      !circc::detail::isSupportedStorageType(alloca.getAddr().getType()) ||
      !hasOnlyAttributes(alloca, {"name", "init", "constant", "alignment"}) ||
      alloca.getAlignment() != circc::detail::naturalAlignment(type))
    return;

  cir::StoreOp initialization;
  llvm::SmallVector<cir::LoadOp> loads;
  for (mlir::OpOperand &use : alloca.getAddr().getUses()) {
    mlir::Operation *user = use.getOwner();
    if (user->getParentOfType<cir::FuncOp>() != function ||
        !hasOnlyAttributes(user, {"alignment"}))
      return;
    // Removing a slot must not conceal qualifiers, specialized accesses, or
    // inconsistent alignment facts. Omitted access alignment is ordinary.
    if (mlir::Attribute attribute = user->getAttr("alignment")) {
      auto alignment = mlir::dyn_cast<mlir::IntegerAttr>(attribute);
      if (!alignment || !alignment.getType().isInteger(64) ||
          alignment.getValue().getZExtValue() != alloca.getAlignment())
        return;
    }
    if (auto store = mlir::dyn_cast<cir::StoreOp>(user)) {
      if (initialization || store.getAddr() != alloca.getAddr() ||
          store.getValue().getType() != type)
        return;
      initialization = store;
    } else if (auto load = mlir::dyn_cast<cir::LoadOp>(user)) {
      if (load.getAddr() != alloca.getAddr() || load.getType() != type)
        return;
      loads.push_back(load);
    } else {
      // In particular, do not promote an escaped slot address.
      return;
    }
  }

  if (!initialization)
    return;
  auto argument =
      mlir::dyn_cast<mlir::BlockArgument>(initialization.getValue());
  if (!argument || argument.getOwner() != &function.getBody().front() ||
      argument.getType() != type ||
      !dominance.hasSSADominance(initialization->getBlock()) ||
      !dominance.dominates(alloca.getAddr(), initialization.getOperation()) ||
      !dominance.dominates(argument, initialization.getOperation()))
    return;
  for (cir::LoadOp load : loads)
    if (!dominance.hasSSADominance(load->getBlock()) ||
        !dominance.dominates(initialization.getOperation(),
                             load.getOperation()) ||
        !dominance.dominates(argument, load.getOperation()))
      return;

  for (cir::LoadOp load : loads) {
    load.getResult().replaceAllUsesWith(argument);
    load.erase();
  }
  initialization.erase();
  alloca.erase();
}

// These are value-validity facts, not ABI-changing parameter attributes. They
// remain on the target, which is also validated by the normal function
// lowering.
bool hasOrdinaryConstructorArguments(cir::FuncOp function) {
  mlir::ArrayAttr attributes = function.getArgAttrsAttr();
  if (!attributes)
    return true;
  llvm::ArrayRef<mlir::Type> inputs = function.getFunctionType().getInputs();
  if (attributes.size() != inputs.size())
    return false;
  for (auto [type, entry] : llvm::zip(inputs, attributes)) {
    auto dictionary = mlir::dyn_cast<mlir::DictionaryAttr>(entry);
    if (!dictionary)
      return false;
    for (mlir::NamedAttribute attribute : dictionary) {
      llvm::StringRef name = attribute.getName().getValue();
      if (name == "llvm.noundef") {
        if (!mlir::isa<mlir::UnitAttr>(attribute.getValue()))
          return false;
        continue;
      }
      auto pointer = mlir::dyn_cast<cir::PointerType>(type);
      if (!pointer || pointer.getAddrSpace())
        return false;
      if (name == "llvm.nonnull") {
        if (!mlir::isa<mlir::UnitAttr>(attribute.getValue()))
          return false;
        continue;
      }
      if (name != "llvm.align" && name != "llvm.dereferenceable")
        return false;
      auto integer = mlir::dyn_cast<mlir::IntegerAttr>(attribute.getValue());
      if (!integer || !integer.getType().isInteger(64) || integer.getInt() <= 0)
        return false;
      if (name == "llvm.align" &&
          (!llvm::isPowerOf2_64(integer.getInt()) ||
           static_cast<uint64_t>(integer.getInt()) !=
               circc::detail::naturalAlignment(pointer.getPointee())))
        return false;
    }
  }
  return true;
}

mlir::LogicalResult validateConstructor(cir::FuncOp function) {
  if (!hasOnlyAttributes(function,
                         {"sym_name", "function_type", "global_visibility",
                          "linkage", "calling_conv", "sym_visibility",
                          "dso_local", "aliasee", "func_info", "inline_kind",
                          "arg_attrs", "res_attrs", "cir.target-cpu",
                          "cir.target-features", "cir.tune-cpu"}) ||
      function.getLinkage() != cir::GlobalLinkageKind::ExternalLinkage ||
      function.getCallingConv() != cir::CallingConv::C ||
      function.getGlobalVisibility() != cir::VisibilityKind::Default ||
      (function.getSymVisibility() &&
       (!function.getBody().empty() ||
        *function.getSymVisibility() != "private")) ||
      (function.getInlineKind() &&
       *function.getInlineKind() != cir::InlineKind::NoInline) ||
      !hasOrdinaryConstructorArguments(function) ||
      (function.getResAttrsAttr() && !function.getResAttrsAttr().empty()))
    return function.emitError(
        "constructor alias normalization does not support these function "
        "attributes, linkage, visibility, or calling convention");

  for (llvm::StringRef name :
       {"cir.target-cpu", "cir.target-features", "cir.tune-cpu"})
    if (mlir::Attribute attribute = function->getAttr(name);
        attribute && !mlir::isa<mlir::StringAttr>(attribute))
      return function.emitError(
          "constructor target attributes must be strings");

  auto constructor =
      mlir::dyn_cast_or_null<cir::CXXCtorAttr>(function.getFuncInfoAttr());
  if (!constructor || constructor.getCtorKind() != cir::CtorKind::Custom ||
      constructor.getIsTrivial())
    return function.emitError(
        "constructor alias normalization requires a nontrivial custom "
        "constructor func_info");
  auto record = mlir::dyn_cast<cir::StructType>(constructor.getType());
  if (!record || record.isIncomplete() ||
      !circc::detail::isSupportedStorageType(record))
    return function.emitError(
        "constructor alias normalization requires a complete flat record type");

  cir::FuncType type = function.getFunctionType();
  if (type.isVarArg() || !type.hasVoidReturn() || type.getInputs().empty())
    return function.emitError(
        "constructor alias normalization requires a nonvariadic void "
        "function with an explicit this pointer");
  auto thisType = mlir::dyn_cast<cir::PointerType>(type.getInputs().front());
  if (!thisType || thisType.getAddrSpace() || thisType.getPointee() != record)
    return function.emitError(
        "constructor explicit this pointer must match its func_info record");
  return mlir::success();
}

mlir::LogicalResult validateAlias(cir::FuncOp alias, cir::FuncOp target) {
  // Upstream isDeclaration() is false for aliases even when their body is
  // empty. Test the region itself so an alias definition cannot be discarded.
  if (!alias.getBody().empty())
    return alias.emitError("constructor alias must have no body");
  // The frontend prints no alias parameter annotations, but parsing still
  // materializes an empty dictionary per argument. Accept only those empty
  // dictionaries so normalization cannot discard distinct validity facts.
  mlir::ArrayAttr arguments = alias.getArgAttrsAttr();
  bool hasArgumentAnnotations =
      arguments &&
      (arguments.size() != alias.getFunctionType().getInputs().size() ||
       llvm::any_of(arguments, [](mlir::Attribute entry) {
         auto attributes = mlir::dyn_cast<mlir::DictionaryAttr>(entry);
         return !attributes || !attributes.empty();
       }));
  if (!hasOnlyAttributes(alias,
                         {"sym_name", "function_type", "global_visibility",
                          "linkage", "calling_conv", "sym_visibility",
                          "dso_local", "aliasee", "func_info", "arg_attrs"}) ||
      hasArgumentAnnotations)
    return alias.emitError("constructor alias has unsupported attributes: ")
           << alias->getAttrDictionary();
  if (!target)
    return alias.emitError("constructor alias target must name a cir.func");
  if (target == alias || target.getAliasee())
    return alias.emitError(
        "constructor alias cycles and chains are not supported");
  if (target.getBody().empty())
    return alias.emitError("constructor alias target must have a definition");
  if (alias.getFunctionType() != target.getFunctionType())
    return alias.emitError(
        "constructor alias and target must have identical function types");
  if (mlir::failed(validateConstructor(alias)) ||
      mlir::failed(validateConstructor(target)))
    return mlir::failure();
  if (alias.getFuncInfoAttr() != target.getFuncInfoAttr())
    return alias.emitError("constructor alias and target must have identical "
                           "constructor func_info");
  if (alias.getDsoLocal() != target.getDsoLocal())
    return alias.emitError(
        "constructor alias and target must have matching dso_local");
  return mlir::success();
}

} // namespace

mlir::LogicalResult
circc::detail::prepareObjects(mlir::ModuleOp preparedModule) {
  llvm::SmallVector<std::pair<cir::FuncOp, cir::FuncOp>> aliases;
  // Validate every pair before replacing any references: otherwise an earlier
  // rewrite could turn an unsupported chain into an apparently simple alias.
  for (cir::FuncOp function : preparedModule.getOps<cir::FuncOp>()) {
    if (!function.getAliasee())
      continue;
    auto target =
        mlir::dyn_cast_or_null<cir::FuncOp>(mlir::SymbolTable::lookupSymbolIn(
            preparedModule.getOperation(), function.getAliaseeAttr()));
    if (mlir::failed(validateAlias(function, target)))
      return mlir::failure();
    aliases.emplace_back(function, target);
  }

  if (!aliases.empty()) {
    // The module's own attributes are outside the symbol scope rewritten by
    // replaceAllSymbolUses. Do not erase an alias mentioned by that metadata.
    auto moduleUses =
        mlir::SymbolTable::getSymbolUses(preparedModule.getOperation());
    if (!moduleUses)
      return preparedModule.emitError("could not inspect module symbol uses");
    for (const mlir::SymbolTable::SymbolUse &use : *moduleUses)
      for (auto &entry : aliases)
        if (use.getSymbolRef().getRootReference() ==
            entry.first.getSymNameAttr())
          return preparedModule.emitError(
              "constructor aliases in module attributes are not supported");

    // Native symbol-use replacement does not traverse nested symbol tables.
    // Reject those scopes so erasure cannot leave undiscovered references.
    auto result = preparedModule.walk([&](mlir::Operation *operation) {
      if (operation != preparedModule.getOperation() &&
          operation->hasTrait<mlir::OpTrait::SymbolTable>()) {
        operation->emitError("constructor aliases require a flat symbol table");
        return mlir::WalkResult::interrupt();
      }
      return mlir::WalkResult::advance();
    });
    if (result.wasInterrupted())
      return mlir::failure();
  }
  for (auto [alias, target] : aliases) {
    if (mlir::failed(mlir::SymbolTable::replaceAllSymbolUses(
            alias.getOperation(), target.getSymNameAttr(),
            preparedModule.getOperation())) ||
        !mlir::SymbolTable::symbolKnownUseEmpty(alias.getOperation(),
                                                preparedModule.getOperation()))
      return alias.emitError(
          "could not replace all constructor alias symbol uses");
    alias.erase();
  }

  for (cir::FuncOp function : preparedModule.getOps<cir::FuncOp>()) {
    if (function.getBody().empty())
      continue;
    llvm::SmallVector<cir::AllocaOp> allocas;
    function.getBody().walk([&](cir::AllocaOp alloca) {
      if (alloca.getConstant())
        allocas.push_back(alloca);
    });
    mlir::DominanceInfo dominance(function.getOperation());
    for (cir::AllocaOp alloca : allocas)
      foldReferenceParameter(alloca, function, dominance);
  }
  return mlir::success();
}
