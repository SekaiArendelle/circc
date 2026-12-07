#include "PrepareCIR.h"

#include "PrepareObjects.h"

#include "RecordLowering.h"

#include "clang/CIR/Dialect/IR/CIRDialect.h"
#include "clang/CIR/Dialect/Passes.h"

#include "mlir/IR/Dominance.h"
#include "mlir/IR/Verifier.h"
#include "mlir/Pass/PassManager.h"

#include "llvm/ADT/APFloat.h"
#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringRef.h"

#include <utility>

namespace {

enum class RegionKind { Function, Scope, If, Ternary, Condition, Body, Step };

bool isSupportedScalar(mlir::Type type) {
  if (auto integer = mlir::dyn_cast<cir::IntType>(type))
    return !integer.isBitInt() &&
           llvm::is_contained({8U, 16U, 32U, 64U}, integer.getWidth());
  if (mlir::isa<cir::BoolType, cir::SingleType, cir::DoubleType>(type))
    return true;
  if (auto pointer = mlir::dyn_cast<cir::PointerType>(type))
    return !pointer.getAddrSpace() &&
           circc::detail::isSupportedStorageType(pointer.getPointee());
  return false;
}

bool hasOnlyAttributes(mlir::Operation *operation,
                       llvm::ArrayRef<llvm::StringRef> names) {
  return llvm::all_of(
      operation->getAttrs(), [names](mlir::NamedAttribute attr) {
        return llvm::is_contained(names, attr.getName().getValue());
      });
}

// The frontend has already evaluated these scalar initializers. Remove only
// their unobservable storage; ordinary locals still follow the usual lowering.
void foldConstantAlloca(cir::AllocaOp alloca, mlir::DominanceInfo &dominance) {
  if (alloca.isDynamic() || !alloca.getInit() || !alloca.getConstant() ||
      !isSupportedScalar(alloca.getAddr().getType()) ||
      !hasOnlyAttributes(alloca, {"name", "init", "constant", "alignment"}))
    return;

  mlir::Type type = alloca.getAllocaType();
  cir::StoreOp initialization;
  llvm::SmallVector<cir::LoadOp> loads;
  for (mlir::OpOperand &use : alloca.getAddr().getUses()) {
    mlir::Operation *user = use.getOwner();
    // Do not discard qualifiers, metadata, or specialized access semantics.
    // Alignment may be omitted or match the storage's explicit alignment.
    if (!hasOnlyAttributes(user, {"alignment"}))
      return;
    if (auto alignment = user->getAttrOfType<mlir::IntegerAttr>("alignment");
        alignment &&
        alignment.getValue().getZExtValue() != alloca.getAlignment())
      return;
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
      return;
    }
  }

  // Even unused storage must have exactly one literal initialization. A bare
  // const alloca remains unsupported rather than concealing an invalid input.
  if (!initialization)
    return;
  auto constant = initialization.getValue().getDefiningOp<cir::ConstantOp>();
  if (!constant || constant.getType() != type ||
      constant.getValue().getType() != type ||
      !hasOnlyAttributes(constant, {"value"}) ||
      (!mlir::isa<cir::BoolAttr, cir::IntAttr, cir::FPAttr>(
           constant.getValue()) &&
       !constant.isNullPtr()))
    return;
  if (auto floating = mlir::dyn_cast<cir::FPAttr>(constant.getValue());
      floating && !floating.getValue().isFinite())
    return;

  if (!dominance.hasSSADominance(initialization->getBlock()) ||
      !dominance.dominates(alloca.getAddr(), initialization.getOperation()) ||
      !dominance.dominates(constant.getResult(), initialization.getOperation()))
    return;
  for (cir::LoadOp load : loads)
    if (!dominance.hasSSADominance(load->getBlock()) ||
        !dominance.dominates(initialization.getOperation(),
                             load.getOperation()))
      return;

  // Reuse the original literal, preserving its type and floating-point bits.
  // Its definition dominates the store, which dominates every replaced load.
  for (cir::LoadOp load : loads) {
    load.getResult().replaceAllUsesWith(constant.getResult());
    load.erase();
  }
  initialization.erase();
  alloca.erase();
  if (constant.getResult().use_empty())
    constant.erase();
}

bool isSupportedStructured(mlir::Operation *operation) {
  return mlir::isa<cir::ScopeOp, cir::IfOp, cir::TernaryOp, cir::WhileOp,
                   cir::DoWhileOp, cir::ForOp>(operation);
}

mlir::LogicalResult checkLoopExit(mlir::Operation *operation) {
  // The upstream loop pattern rewrites exits only in the loop body. An
  // ancestor-loop trait alone also admits exits in conditions and steps.
  for (mlir::Region *region = operation->getParentRegion(); region;
       region = region->getParentOp()->getParentRegion()) {
    if (auto loop =
            mlir::dyn_cast<cir::LoopOpInterface>(region->getParentOp())) {
      if (region == &loop.getBody())
        return mlir::success();
      return operation->emitError(
          "break and continue are supported only in loop bodies");
    }
  }
  return operation->emitError("break and continue require a supported loop");
}

mlir::LogicalResult checkRegion(mlir::Region &region, RegionKind kind,
                                mlir::TypeRange results = {}) {
  mlir::Operation *parent = region.getParentOp();
  if (region.empty())
    return parent->emitError("expected a nonempty region for CIR preparation");
  if (kind != RegionKind::Function && region.front().getNumArguments() != 0)
    return parent->emitError(
        "structured region entry arguments are not supported");

  for (mlir::Block &block : region) {
    if (block.empty() || !block.back().hasTrait<mlir::OpTrait::IsTerminator>())
      return parent->emitError(
          "expected a terminated block for CIR preparation");
    mlir::Operation *terminator = &block.back();
    if (auto yield = mlir::dyn_cast<cir::YieldOp>(terminator)) {
      if (kind == RegionKind::Function)
        return yield.emitError("yield is not supported at function level");
      if (kind == RegionKind::Condition)
        return yield.emitError(
            "yield is not supported in a loop condition region");
      // Scope/if/ternary flattening rewrites only the last block's yield.
      // Loop bodies are different: the loop pattern rewrites every yield.
      if (kind != RegionKind::Body && &block != &region.back())
        return yield.emitError("only the last block of this region may yield "
                               "during CIR preparation");
      if (!llvm::equal(yield.getOperandTypes(), results))
        return yield.emitError("yield types must match the structured results");
    } else if (mlir::isa<cir::ConditionOp>(terminator)) {
      if (kind != RegionKind::Condition || &block != &region.back())
        return terminator->emitError("condition is supported only at the end "
                                     "of a loop condition region");
    }
  }

  // These are casts in the pinned upstream loop pattern, rather than verified
  // LoopOpInterface invariants. Check them before invoking that pattern.
  mlir::Operation *last = &region.back().back();
  if (kind == RegionKind::Condition && !mlir::isa<cir::ConditionOp>(last))
    return last->emitError("loop condition region must end with cir.condition");
  if (kind == RegionKind::Step && !mlir::isa<cir::YieldOp>(last))
    return last->emitError("loop step region must end with cir.yield");
  if (kind == RegionKind::Ternary && !mlir::isa<cir::YieldOp>(last))
    return last->emitError("ternary region must end with cir.yield");
  return mlir::success();
}

mlir::LogicalResult checkOperation(mlir::Operation *operation) {
  if (auto alloca = mlir::dyn_cast<cir::AllocaOp>(operation)) {
    // HoistAllocas removes const on moved allocas. Reject these attributes even
    // in flat functions so preparation cannot conceal a downstream rejection.
    if (alloca.isDynamic() || alloca.getConstant() ||
        alloca.getCleanupDestSlot() || alloca.getAnnotations())
      return alloca.emitError("dynamic, const, cleanup, and annotated allocas "
                              "are not yet supported");
    if (!circc::detail::isSupportedStorageType(alloca.getAllocaType()))
      return alloca.emitError(
          "only scalar and supported record static allocas are supported by "
          "CIR preparation");
    return mlir::success();
  }

  if (isSupportedStructured(operation)) {
    if ((!mlir::isa<cir::ScopeOp, cir::TernaryOp>(operation) &&
         operation->getNumResults() != 0) ||
        operation->getNumResults() > 1)
      return operation->emitError(
          "only scopes and ternaries may produce one scalar region result");
    for (mlir::Type type : operation->getResultTypes())
      if (!isSupportedScalar(type))
        return operation->emitError(
                   "only scalar structured region results are supported, got ")
               << type;

    if (auto scope = mlir::dyn_cast<cir::ScopeOp>(operation))
      return checkRegion(scope.getScopeRegion(), RegionKind::Scope,
                         scope.getResultTypes());
    if (auto ifOp = mlir::dyn_cast<cir::IfOp>(operation)) {
      if (mlir::failed(checkRegion(ifOp.getThenRegion(), RegionKind::If)))
        return mlir::failure();
      if (!ifOp.getElseRegion().empty())
        return checkRegion(ifOp.getElseRegion(), RegionKind::If);
      return mlir::success();
    }
    if (auto ternary = mlir::dyn_cast<cir::TernaryOp>(operation)) {
      if (mlir::failed(checkRegion(ternary.getTrueRegion(), RegionKind::Ternary,
                                   ternary.getResultTypes())))
        return mlir::failure();
      return checkRegion(ternary.getFalseRegion(), RegionKind::Ternary,
                         ternary.getResultTypes());
    }

    auto loop = mlir::cast<cir::LoopOpInterface>(operation);
    if (mlir::failed(checkRegion(loop.getCond(), RegionKind::Condition)) ||
        mlir::failed(checkRegion(loop.getBody(), RegionKind::Body)))
      return mlir::failure();
    if (mlir::Region *step = loop.maybeGetStep())
      return checkRegion(*step, RegionKind::Step);
    return mlir::success();
  }

  // In particular, do not invoke upstream cleanup, EH, switch, coroutine, or
  // aggregate-region patterns, which require other lowering stages.
  if (operation->getNumRegions() != 0)
    return operation->emitError(
               "unsupported region operation for CIR preparation: ")
           << operation->getName();
  if (mlir::isa<cir::BreakOp, cir::ContinueOp>(operation))
    return checkLoopExit(operation);
  if (operation->hasTrait<mlir::OpTrait::IsTerminator>() &&
      !mlir::isa<cir::BrOp, cir::BrCondOp, cir::ReturnOp, cir::YieldOp,
                 cir::ConditionOp, cir::TrapOp, cir::UnreachableOp>(operation))
    return operation->emitError("unsupported terminator for CIR preparation");
  return mlir::success();
}

} // namespace

mlir::FailureOr<mlir::OwningOpRef<mlir::ModuleOp>>
circc::prepareCIR(mlir::ModuleOp sourceModule) {
  mlir::OwningOpRef<mlir::ModuleOp> prepared = sourceModule.clone();
  if (mlir::failed(circc::detail::prepareObjects(*prepared)))
    return mlir::failure();
  llvm::SmallVector<cir::FuncOp> structuredFunctions;

  // Fold only on the owned clone, before preflight rejects remaining const
  // allocas. Collect first because folding can erase other walked operations.
  for (cir::FuncOp function : prepared->getOps<cir::FuncOp>()) {
    llvm::SmallVector<cir::AllocaOp> allocas;
    function.getBody().walk([&](cir::AllocaOp alloca) {
      if (alloca.getConstant())
        allocas.push_back(alloca);
    });
    mlir::DominanceInfo dominance(function.getOperation());
    for (cir::AllocaOp alloca : allocas)
      foldConstantAlloca(alloca, dominance);
  }

  // Preflight the entire clone before running any passes. In particular, an
  // unsupported region must never reach an upstream flattening pattern.
  for (mlir::Operation &operation : prepared->getBody()->getOperations()) {
    if (auto function = mlir::dyn_cast<cir::FuncOp>(operation)) {
      if (function.isDeclaration())
        continue;
      if (mlir::failed(checkRegion(function.getBody(), RegionKind::Function)))
        return mlir::failure();
      bool hasStructuredOps = false;
      auto result = function.getBody().walk<mlir::WalkOrder::PreOrder>(
          [&](mlir::Operation *nested) {
            if (mlir::failed(checkOperation(nested)))
              return mlir::WalkResult::interrupt();
            hasStructuredOps |= isSupportedStructured(nested);
            return mlir::WalkResult::advance();
          });
      if (result.wasInterrupted())
        return mlir::failure();
      if (hasStructuredOps)
        structuredFunctions.push_back(function);
    } else if (auto global = mlir::dyn_cast<cir::GlobalOp>(operation)) {
      if (!global.getCtorRegion().empty() || !global.getDtorRegion().empty()) {
        global.emitError(
            "global constructors and destructors are not yet supported");
        return mlir::failure();
      }
    } else if (operation.getNumRegions() != 0) {
      operation.emitError(
          "unsupported top-level region operation for CIR preparation");
      return mlir::failure();
    }
  }

  if (mlir::failed(mlir::verify(*prepared)))
    return mlir::failure();
  if (structuredFunctions.empty())
    return std::move(prepared);

  // Run on individual structured functions so even flat functions in a mixed
  // module retain their original alloca ordering and generated text.
  mlir::PassManager passes(sourceModule.getContext(),
                           cir::FuncOp::getOperationName());
  passes.enableVerifier();
  passes.addPass(mlir::createHoistAllocasPass());
  passes.addPass(mlir::createCIRFlattenCFGPass());
  for (cir::FuncOp function : structuredFunctions) {
    if (mlir::failed(passes.run(function)))
      return mlir::failure();
    for (mlir::Block &block : function.getBody())
      for (mlir::Operation &operation : block)
        if (operation.getNumRegions() != 0 ||
            mlir::isa<cir::YieldOp, cir::ConditionOp, cir::BreakOp,
                      cir::ContinueOp>(operation)) {
          operation.emitError(
              "structured control flow remained after CIR preparation");
          return mlir::failure();
        }
  }
  if (mlir::failed(mlir::verify(*prepared)))
    return mlir::failure();
  return std::move(prepared);
}
