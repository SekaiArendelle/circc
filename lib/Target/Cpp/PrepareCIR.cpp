#include "PrepareCIR.h"

#include "ArrayLowering.h"
#include "PrepareObjects.h"

#include "RecordLowering.h"

#include "clang/CIR/Dialect/IR/CIRDialect.h"
#include "clang/CIR/Dialect/Passes.h"

#include "mlir/IR/Block.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/Dominance.h"
#include "mlir/IR/Verifier.h"
#include "mlir/Pass/PassManager.h"

#include "llvm/ADT/APFloat.h"
#include "llvm/ADT/APInt.h"
#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringRef.h"

#include <cstdint>
#include <utility>

namespace {

enum class RegionKind {
  Function,
  Scope,
  If,
  Ternary,
  Condition,
  Body,
  Step,
  Case
};

bool isSupportedScalar(mlir::Type type) {
  if (auto integer = mlir::dyn_cast<cir::IntType>(type))
    return !integer.isBitInt() &&
           llvm::is_contained({8U, 16U, 32U, 64U}, integer.getWidth());
  if (mlir::isa<cir::BoolType, cir::SingleType, cir::DoubleType>(type))
    return true;
  if (mlir::isa<cir::PointerType>(type))
    return circc::detail::isSupportedStorageType(type);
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
                   cir::DoWhileOp, cir::ForOp, cir::SwitchOp>(operation);
}

mlir::LogicalResult checkStructuredExit(mlir::Operation *operation) {
  // Break targets the nearest loop or switch; continue skips switches. The
  // upstream loop pattern rewrites exits only in its body, not cond or step.
  for (mlir::Region *region = operation->getParentRegion(); region;
       region = region->getParentOp()->getParentRegion()) {
    if (mlir::isa<cir::BreakOp>(operation) &&
        mlir::isa<cir::SwitchOp>(region->getParentOp()))
      return mlir::success();
    if (auto loop =
            mlir::dyn_cast<cir::LoopOpInterface>(region->getParentOp())) {
      if (region == &loop.getBody())
        return mlir::success();
      return operation->emitError(
          "break and continue targeting a loop are supported only in its body");
    }
  }
  return operation->emitError(
      "break requires a supported loop or switch; continue requires a loop");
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
      // Loop and case bodies rewrite every yield.
      if (kind != RegionKind::Body && kind != RegionKind::Case &&
          &block != &region.back())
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

mlir::LogicalResult checkSwitchValues(mlir::Operation *operation,
                                      mlir::ArrayAttr values,
                                      cir::IntType selectorType,
                                      llvm::DenseSet<llvm::APInt> &seen) {
  for (mlir::Attribute value : values) {
    auto integer = mlir::dyn_cast<cir::IntAttr>(value);
    if (!integer || integer.getType() != selectorType ||
        integer.getValue().getBitWidth() != selectorType.getWidth())
      return operation->emitError(
          "switch case values must be CIR integers of the selector type");
    if (!seen.insert(integer.getValue()).second)
      return operation->emitError("duplicate switch case value");
  }
  return mlir::success();
}

mlir::LogicalResult checkSwitch(cir::SwitchOp switchOp) {
  if (switchOp->getNumOperands() != 1 || switchOp->getNumRegions() != 1 ||
      switchOp->getNumResults() != 0 || switchOp->getNumSuccessors() != 0 ||
      !hasOnlyAttributes(switchOp, {"all_enum_cases_covered"}))
    return switchOp.emitError("unsupported switch shape or attributes");
  auto selectorType =
      mlir::dyn_cast<cir::IntType>(switchOp->getOperand(0).getType());
  if (!selectorType || !isSupportedScalar(selectorType))
    return switchOp.emitError(
        "switch selector must be a fundamental 8/16/32/64-bit CIR integer");

  // isSimpleForm() checks only the first block. FlattenCFG also assumes every
  // case has a following operation and an argument-free, nonempty entry.
  mlir::Region &body = switchOp.getBody();
  if (!body.hasOneBlock() || body.front().empty() ||
      body.front().getNumArguments() != 0)
    return switchOp.emitError(
        "switch body must be one nonempty block without entry arguments");
  auto yield = mlir::dyn_cast<cir::YieldOp>(body.front().back());
  if (!yield || yield->getNumOperands() != 0)
    return switchOp.emitError(
        "switch body must end with an operand-free yield");

  bool hasDefault = false;
  llvm::DenseSet<llvm::APInt> seen;
  for (mlir::Operation &nested : body.front().without_terminator()) {
    auto caseOp = mlir::dyn_cast<cir::CaseOp>(nested);
    if (!caseOp)
      return nested.emitError("switch body may contain only direct cases");
    if (caseOp->getNumOperands() != 0 || caseOp->getNumResults() != 0 ||
        caseOp->getNumSuccessors() != 0 || caseOp->getNumRegions() != 1 ||
        !hasOnlyAttributes(caseOp, {"value", "kind"}))
      return caseOp.emitError("unsupported switch case shape or attributes");
    mlir::ArrayAttr values = caseOp.getProperties().value;
    cir::CaseOpKindAttr kind = caseOp.getProperties().kind;
    if (!values || !kind)
      return caseOp.emitError("switch case requires kind and value attributes");
    if (kind.getValue() == cir::CaseOpKind::Equal) {
      if (values.size() != 1)
        return caseOp.emitError("equal switch case requires exactly one value");
    } else if (kind.getValue() == cir::CaseOpKind::Anyof) {
      if (values.empty())
        return caseOp.emitError(
            "anyof switch case requires at least one value");
    } else if (kind.getValue() == cir::CaseOpKind::Default) {
      if (!values.empty() || hasDefault)
        return caseOp.emitError(
            "switch permits one default case with no values");
      hasDefault = true;
    } else {
      return caseOp.emitError(
          "only equal, anyof, and default switch cases are supported");
    }
    if (mlir::failed(checkSwitchValues(caseOp, values, selectorType, seen)) ||
        mlir::failed(checkRegion(caseOp.getCaseRegion(), RegionKind::Case)))
      return mlir::failure();
  }
  return mlir::success();
}

mlir::LogicalResult checkFlatSwitch(cir::SwitchFlatOp switchOp) {
  if (switchOp->getNumRegions() != 0 || switchOp->getNumResults() != 0 ||
      switchOp->getNumSuccessors() == 0 ||
      !switchOp->getParentOfType<cir::FuncOp>() ||
      !hasOnlyAttributes(switchOp, {"caseValues", "case_operand_segments",
                                    "operandSegmentSizes"}))
    return switchOp.emitError("unsupported flat switch shape or attributes");

  // Read the fixed-size property directly: ODS accessors slice operands using
  // it, and generic verification does not enforce the singleton selector.
  llvm::ArrayRef<int32_t> segments =
      switchOp.getProperties().operandSegmentSizes;
  uint64_t operandCount = 0;
  for (int32_t size : segments) {
    if (size < 0)
      return switchOp.emitError(
          "flat switch operand segments must be nonnegative");
    operandCount += size;
  }
  if (segments[0] != 1 || operandCount != switchOp->getNumOperands())
    return switchOp.emitError("invalid flat switch operand segmentation");

  mlir::ArrayAttr values = switchOp.getProperties().caseValues;
  mlir::DenseI32ArrayAttr caseSegments =
      switchOp.getProperties().case_operand_segments;
  unsigned caseCount = switchOp->getNumSuccessors() - 1;
  if (!values || !caseSegments || values.size() != caseCount ||
      caseSegments.size() != caseCount)
    return switchOp.emitError(
        "flat switch case values, destinations, and operand groups must match");
  unsigned remaining = segments[2];
  for (int32_t size : caseSegments.asArrayRef()) {
    if (size < 0 || static_cast<unsigned>(size) > remaining)
      return switchOp.emitError(
          "invalid flat switch case operand segmentation");
    remaining -= size;
  }
  if (remaining != 0)
    return switchOp.emitError("invalid flat switch case operand segmentation");

  auto selectorType =
      mlir::dyn_cast<cir::IntType>(switchOp->getOperand(0).getType());
  if (!selectorType || !isSupportedScalar(selectorType))
    return switchOp.emitError(
        "switch selector must be a fundamental 8/16/32/64-bit CIR integer");
  llvm::DenseSet<llvm::APInt> seen;
  if (mlir::failed(checkSwitchValues(switchOp, values, selectorType, seen)))
    return mlir::failure();

  // SwitchFlatOp has no BranchOpInterface or custom verifier. Check every edge
  // before indexed successor/group access or the upstream passes can use it.
  unsigned offset = 1;
  for (auto [index, destination] : llvm::enumerate(switchOp->getSuccessors())) {
    if (!destination || destination->getParent() != switchOp->getParentRegion())
      return switchOp.emitError(
          "flat switch destinations must belong to the switch's region");
    unsigned count =
        index == 0 ? segments[1] : caseSegments.asArrayRef()[index - 1];
    auto operands = switchOp->getOperands().slice(offset, count);
    if (destination->getNumArguments() != count ||
        !llvm::equal(operands.getTypes(), destination->getArgumentTypes()))
      return switchOp.emitError(
          "flat switch edge operands must match destination arguments");
    for (mlir::Type type : destination->getArgumentTypes())
      if (!circc::detail::isSupportedStorageType(type))
        return switchOp.emitError(
                   "unsupported flat switch destination argument type: ")
               << type;
    offset += count;
  }
  return mlir::success();
}

void expandFlatSwitch(cir::SwitchFlatOp switchOp) {
  mlir::OpBuilder builder(switchOp);
  mlir::Location location = switchOp.getLoc();
  mlir::Value selector = switchOp.getCondition();
  mlir::Block *defaultDestination = switchOp.getDefaultDestination();
  auto defaultOperands = switchOp.getDefaultOperands();
  for (auto [value, destination, operands] :
       llvm::zip_equal(switchOp.getCaseValues(), switchOp.getCaseDestinations(),
                       switchOp.getCaseOperands())) {
    mlir::Block *next;
    {
      mlir::OpBuilder::InsertionGuard guard(builder);
      next = builder.createBlock(switchOp->getParentRegion());
    }
    auto constant = cir::ConstantOp::create(builder, location,
                                            mlir::cast<cir::IntAttr>(value));
    auto compare = cir::CmpOp::create(builder, location, cir::CmpOpKind::eq,
                                      selector, constant);
    cir::BrCondOp::create(builder, location, compare, destination, next,
                          operands);
    builder.setInsertionPointToEnd(next);
  }
  // Keep the original operation alive until all ranges (especially the final
  // default edge's operands) have been consumed. No selector is reevaluated.
  cir::BrOp::create(builder, location, defaultDestination, defaultOperands);
  switchOp.erase();
}

mlir::LogicalResult checkOperation(mlir::Operation *operation) {
  if (auto alloca = mlir::dyn_cast<cir::AllocaOp>(operation)) {
    // HoistAllocas removes const on moved allocas. Reject these attributes even
    // in flat functions so preparation cannot conceal a downstream rejection.
    if (alloca.isDynamic() || alloca.getConstant() ||
        alloca.getCleanupDestSlot() || alloca.getAnnotations())
      return alloca.emitError("dynamic, const, cleanup, and annotated allocas "
                              "are not yet supported");
    if (!circc::detail::isSupportedStorageType(alloca.getAllocaType()) &&
        !circc::detail::isSupportedArrayStorageType(alloca.getAllocaType()))
      return alloca.emitError(
          "only scalar, supported record, and primitive rank-one array static "
          "allocas are supported by CIR preparation");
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

    if (auto switchOp = mlir::dyn_cast<cir::SwitchOp>(operation))
      return checkSwitch(switchOp);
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

  if (mlir::isa<cir::CaseOp>(operation)) {
    if (!mlir::isa_and_nonnull<cir::SwitchOp>(operation->getParentOp()))
      return operation->emitError("case must be a direct child of a switch");
    // The enclosing switch checked this case's values and region in pre-order.
    return mlir::success();
  }

  // Do not invoke upstream cleanup, EH, coroutine, or aggregate-region
  // patterns, which require other lowering stages.
  if (operation->getNumRegions() != 0)
    return operation->emitError(
               "unsupported region operation for CIR preparation: ")
           << operation->getName();
  if (mlir::isa<cir::BreakOp, cir::ContinueOp>(operation))
    return checkStructuredExit(operation);
  if (operation->hasTrait<mlir::OpTrait::IsTerminator>() &&
      !mlir::isa<cir::BrOp, cir::BrCondOp, cir::SwitchFlatOp, cir::ReturnOp,
                 cir::YieldOp, cir::ConditionOp, cir::TrapOp,
                 cir::UnreachableOp>(operation))
    return operation->emitError("unsupported terminator for CIR preparation");
  return mlir::success();
}

} // namespace

mlir::FailureOr<mlir::OwningOpRef<mlir::ModuleOp>>
circc::prepareCIR(mlir::ModuleOp sourceModule) {
  mlir::OwningOpRef<mlir::ModuleOp> prepared = sourceModule.clone();
  // Validate raw flat-switch properties and edges before preprocessing can
  // query dominance, and before any ODS operand access or upstream pass.
  auto switchPreflight = prepared->walk([](cir::SwitchFlatOp switchOp) {
    if (mlir::failed(checkFlatSwitch(switchOp)))
      return mlir::WalkResult::interrupt();
    return mlir::WalkResult::advance();
  });
  if (switchPreflight.wasInterrupted())
    return mlir::failure();
  if (mlir::failed(circc::detail::prepareObjects(*prepared)) ||
      mlir::failed(circc::detail::prepareArrays(*prepared, sourceModule)))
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
  // Include initially flat functions. Collect and validate all switches before
  // creating dispatch blocks or erasing operations.
  llvm::SmallVector<cir::SwitchFlatOp> flatSwitches;
  for (cir::FuncOp function : prepared->getOps<cir::FuncOp>())
    function.getBody().walk(
        [&](cir::SwitchFlatOp switchOp) { flatSwitches.push_back(switchOp); });
  for (cir::SwitchFlatOp switchOp : flatSwitches)
    if (mlir::failed(checkFlatSwitch(switchOp)))
      return mlir::failure();
  for (cir::SwitchFlatOp switchOp : flatSwitches)
    expandFlatSwitch(switchOp);

  if (mlir::failed(mlir::verify(*prepared)))
    return mlir::failure();
  return std::move(prepared);
}
