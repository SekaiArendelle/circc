#include "RecordLowering.h"

#include "ArrayLowering.h"
#include "CppLowering.h"

#include "clang/CIR/Dialect/IR/CIRDialect.h"

#include "mlir/Dialect/EmitC/IR/EmitC.h"
#include "mlir/IR/AttrTypeSubElements.h"
#include "mlir/IR/SymbolTable.h"
#include "mlir/Interfaces/DataLayoutInterfaces.h"

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/ADT/StringMap.h"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace {

bool hasSupportedRecordIdentity(cir::StructType record) {
  return record.getName() && !record.getName().getValue().empty() &&
         !record.isABIConvertedRecord();
}

bool isSupportedStorageTypeImpl(mlir::Type type,
                                llvm::DenseSet<mlir::Type> &records) {
  if (auto integer = mlir::dyn_cast<cir::IntType>(type))
    return !integer.isBitInt() &&
           llvm::is_contained({8U, 16U, 32U, 64U}, integer.getWidth());
  if (mlir::isa<cir::BoolType, cir::SingleType, cir::DoubleType>(type))
    return true;
  if (auto pointer = mlir::dyn_cast<cir::PointerType>(type)) {
    if (pointer.getAddrSpace())
      return false;
    if (mlir::isa<cir::VoidType>(pointer.getPointee()))
      return true;
    if (auto record = mlir::dyn_cast<cir::StructType>(pointer.getPointee());
        record && record.isIncomplete())
      return hasSupportedRecordIdentity(record) && !record.getPacked() &&
             !record.getPadded();
    return isSupportedStorageTypeImpl(pointer.getPointee(), records);
  }
  auto record = mlir::dyn_cast<cir::StructType>(type);
  if (!record || !hasSupportedRecordIdentity(record) || record.isIncomplete() ||
      record.getMembers().empty() || record.getPacked() || record.getPadded())
    return false;
  if (!records.insert(record).second)
    return true;
  return llvm::all_of(record.getMembers(), [&](mlir::Type member) {
    if (mlir::isa<cir::ArrayType>(member))
      return circc::detail::isSupportedArrayStorageType(member);
    // Keeping by-value record fields out also avoids declaration ordering and
    // recursive by-value layout requirements in this initial subset.
    return !mlir::isa<cir::StructType>(member) &&
           isSupportedStorageTypeImpl(member, records);
  });
}

struct RecordFieldLayout {
  uint64_t size;
  uint64_t alignment;
};

// Call only for an admitted record field. Arrays use scalar element alignment,
// independently of their byte size; standalone align(16) storage is unrelated.
RecordFieldLayout getRecordFieldLayout(mlir::Type type) {
  if (auto array = mlir::dyn_cast<cir::ArrayType>(type)) {
    uint64_t alignment =
        circc::detail::naturalAlignment(array.getElementType());
    // The array storage predicate has already bounded this byte product.
    return {array.getSize() * alignment, alignment};
  }
  uint64_t alignment = circc::detail::naturalAlignment(type);
  return {alignment, alignment};
}

mlir::LogicalResult validateRecord(cir::StructType record,
                                   mlir::DictionaryAttr layouts,
                                   const mlir::DataLayout &dataLayout,
                                   mlir::Operation *context) {
  if (!record.getName() || record.getName().getValue().empty())
    return context->emitError("anonymous records are not yet supported");
  if (record.isABIConvertedRecord())
    return context->emitError("ABI-converted record layouts are not yet "
                              "supported");
  if (record.getPacked() || record.getPadded())
    return context->emitError("packed and explicitly padded records are not "
                              "yet supported");
  // Incomplete types have no storage declaration. Their users must still
  // enforce completeness when allocating or passing an object by value.
  if (record.isIncomplete())
    return mlir::success();
  if (record.getMembers().empty())
    return context->emitError("empty records are not yet supported");
  for (auto [index, member] : llvm::enumerate(record.getMembers())) {
    if (mlir::isa<cir::StructType>(member))
      return context->emitError("nested record fields by value are not yet "
                                "supported; field index ")
             << index;
    if (!(mlir::isa<cir::ArrayType>(member)
              ? circc::detail::isSupportedArrayStorageType(member)
              : circc::detail::isSupportedStorageType(member)))
      return context->emitError("record fields must have supported scalar, "
                                "pointer, or primitive rank-one array types; "
                                "field index ")
             << index << " has type " << member;
  }

  // CIR's size/offset accumulators and CopyOp's byte count narrow to unsigned.
  // Bound the entire layout, including every round-up and final padding,
  // before any native record layout query. The later bit product is uint64_t.
  constexpr uint64_t maximumSize =
      std::min<uint64_t>(std::numeric_limits<uint32_t>::max(),
                         std::numeric_limits<unsigned>::max());
  llvm::SmallVector<RecordFieldLayout> fields;
  llvm::SmallVector<uint64_t> offsets;
  uint64_t recordSize = 0;
  uint64_t recordAlignment = 1;
  for (mlir::Type member : record.getMembers()) {
    RecordFieldLayout field = getRecordFieldLayout(member);
    uint64_t padding =
        (field.alignment - recordSize % field.alignment) % field.alignment;
    if (padding > maximumSize - recordSize ||
        field.size > maximumSize - recordSize - padding)
      return context->emitError(
          "record layout byte size must fit in uint32_t and unsigned");
    recordSize += padding;
    offsets.push_back(recordSize);
    recordSize += field.size;
    recordAlignment = std::max(recordAlignment, field.alignment);
    fields.push_back(field);
  }
  uint64_t padding =
      (recordAlignment - recordSize % recordAlignment) % recordAlignment;
  if (padding > maximumSize - recordSize)
    return context->emitError(
        "record layout byte size must fit in uint32_t and unsigned");
  recordSize += padding;

  for (auto [index, member] : llvm::enumerate(record.getMembers())) {
    RecordFieldLayout field = fields[index];
    auto size = dataLayout.getTypeSize(member);
    if (size.isScalable() || size.getFixedValue() != field.size ||
        dataLayout.getTypeABIAlignment(member) != field.alignment)
      return context->emitError("record field data layout does not match the "
                                "conventional C scalar/pointer/array layout");
    if (cir::RecordType(record).getElementOffset(dataLayout, index) !=
        offsets[index])
      return context->emitError("record field offset does not match the "
                                "natural C struct layout");
  }
  auto size = dataLayout.getTypeSize(record);
  if (size.isScalable() || size.getFixedValue() != recordSize ||
      dataLayout.getTypeABIAlignment(record) != recordAlignment)
    return context->emitError("record data layout does not match the natural "
                              "C struct layout");

  // Hand-written CIR may omit ABI metadata and use the conventional layout.
  // Do not call cir::getRecordLayout: absent dictionaries/entries assert.
  if (mlir::Attribute attribute =
          layouts ? layouts.get(record.getName()) : mlir::Attribute{}) {
    auto layout = mlir::dyn_cast<cir::RecordLayoutAttr>(attribute);
    if (!layout)
      return context->emitError("expected cir.record_layout metadata for ")
             << record.getName();
    uint64_t alignment = circc::detail::naturalAlignment(record);
    if (layout.getRecordAlign() != alignment)
      return context->emitError("record alignment ")
             << layout.getRecordAlign()
             << " does not match the natural C struct alignment " << alignment
             << "; packed and over-aligned record layouts are not yet "
                "supported";
    if (!layout.getHasTrivialDtor() ||
        layout.getArgPassingKind() != cir::ArgPassingKind::CanPassInRegs)
      return context->emitError("records with nontrivial destruction or "
                                "special C++ argument passing are not yet "
                                "supported");
  }
  return mlir::success();
}

} // namespace

namespace circc::detail {

std::string getRecordTypeName(cir::StructType type) {
  if (!type.getName() || type.getName().getValue().empty())
    return {};
  return "circc_record_" +
         llvm::toHex(type.getPrefixedName(), /*LowerCase=*/true);
}

std::string getRecordFieldName(unsigned index) {
  return "circc_field_" + std::to_string(index);
}

bool isSupportedStorageType(mlir::Type type) {
  llvm::DenseSet<mlir::Type> records;
  return isSupportedStorageTypeImpl(type, records);
}

uint64_t naturalAlignment(mlir::Type type) {
  if (auto integer = mlir::dyn_cast<cir::IntType>(type)) {
    if (integer.isBitInt() ||
        !llvm::is_contained({8U, 16U, 32U, 64U}, integer.getWidth()))
      return 0;
    return integer.getWidth() / 8;
  }
  if (mlir::isa<cir::BoolType>(type))
    return 1;
  if (mlir::isa<cir::SingleType>(type))
    return 4;
  if (mlir::isa<cir::DoubleType>(type))
    return 8;
  if (auto pointer = mlir::dyn_cast<cir::PointerType>(type))
    return pointer.getAddrSpace() ? 0 : 8;
  if (auto record = mlir::dyn_cast<cir::StructType>(type);
      record && isSupportedStorageType(record)) {
    uint64_t alignment = 1;
    for (mlir::Type member : record.getMembers())
      alignment = std::max(alignment, getRecordFieldLayout(member).alignment);
    return alignment;
  }
  return 0;
}

mlir::LogicalResult lowerRecordDeclarations(mlir::ModuleOp sourceModule,
                                            mlir::OpBuilder &builder) {
  mlir::DictionaryAttr layouts;
  if (auto attribute =
          sourceModule->getAttr(cir::CIRDialect::getRecordLayoutsAttrName())) {
    layouts = mlir::dyn_cast<mlir::DictionaryAttr>(attribute);
    if (!layouts)
      return sourceModule.emitError("cir.record_layouts must be a dictionary");
  }

  mlir::DataLayout dataLayout(sourceModule);
  llvm::SmallVector<cir::StructType> records;
  llvm::DenseMap<mlir::Type, mlir::Operation *> origins;
  llvm::StringMap<mlir::Operation *> symbols;
  mlir::Operation *context = sourceModule;
  mlir::AttrTypeWalker walker;
  walker.addWalk([&](mlir::Type type) -> mlir::WalkResult {
    if (mlir::isa<cir::UnionType>(type)) {
      context->emitError("union records are not yet supported");
      return mlir::WalkResult::interrupt();
    }
    if (auto record = mlir::dyn_cast<cir::StructType>(type)) {
      records.push_back(record);
      origins.try_emplace(record, context);
      // StructType's handwritten storage key is not a tuple, so MLIR's
      // generic subelement walker does not expose its mutable members.
      // AttrTypeWalker caches visited types before invoking this callback,
      // which makes explicit traversal of self/mutually recursive records safe.
      for (mlir::Type member : record.getMembers())
        if (walker.walk<mlir::WalkOrder::PreOrder>(member).wasInterrupted())
          return mlir::WalkResult::interrupt();
    }
    return mlir::WalkResult::advance();
  });
  walker.addWalk([&](cir::BitfieldInfoAttr) -> mlir::WalkResult {
    context->emitError("record bitfields are not yet supported");
    return mlir::WalkResult::interrupt();
  });

  auto result = sourceModule.walk<mlir::WalkOrder::PreOrder>(
      [&](mlir::Operation *operation) -> mlir::WalkResult {
        context = operation;
        if (auto name = operation->getAttrOfType<mlir::StringAttr>(
                mlir::SymbolTable::getSymbolAttrName()))
          symbols.try_emplace(name.getValue(), operation);
        // The attribute dictionary includes inherent properties such as CIR
        // function signatures and allocation types, even for declarations.
        if (walker
                .walk<mlir::WalkOrder::PreOrder>(operation->getAttrDictionary())
                .wasInterrupted() ||
            walker.walk<mlir::WalkOrder::PreOrder>(operation->getLoc())
                .wasInterrupted())
          return mlir::WalkResult::interrupt();
        for (mlir::Type type : operation->getOperandTypes())
          if (walker.walk<mlir::WalkOrder::PreOrder>(type).wasInterrupted())
            return mlir::WalkResult::interrupt();
        for (mlir::Type type : operation->getResultTypes())
          if (walker.walk<mlir::WalkOrder::PreOrder>(type).wasInterrupted())
            return mlir::WalkResult::interrupt();
        for (mlir::Region &region : operation->getRegions())
          for (mlir::Block &block : region)
            for (mlir::BlockArgument argument : block.getArguments())
              if (walker.walk<mlir::WalkOrder::PreOrder>(argument.getType())
                      .wasInterrupted() ||
                  walker.walk<mlir::WalkOrder::PreOrder>(argument.getLoc())
                      .wasInterrupted())
                return mlir::WalkResult::interrupt();
        return mlir::WalkResult::advance();
      });
  if (result.wasInterrupted())
    return mlir::failure();

  llvm::sort(records, [](cir::StructType lhs, cir::StructType rhs) {
    return getRecordTypeName(lhs) < getRecordTypeName(rhs);
  });
  llvm::StringMap<cir::StructType> names;
  llvm::SmallVector<llvm::SmallVector<mlir::Type>> fieldTypes(records.size());
  for (auto [index, record] : llvm::enumerate(records)) {
    mlir::Operation *origin = origins.lookup(record);
    if (mlir::failed(validateRecord(record, layouts, dataLayout, origin)))
      return mlir::failure();
    std::string name = getRecordTypeName(record);
    if (auto symbol = symbols.find(name); symbol != symbols.end()) {
      auto diagnostic = origin->emitError("generated record name '");
      diagnostic << name << "' collides with a source symbol";
      diagnostic.attachNote(symbol->second->getLoc())
          << "source symbol is declared here";
      return mlir::failure();
    }
    auto [found, inserted] = names.try_emplace(name, record);
    if (!inserted && found->second != record)
      return origin->emitError("generated record name '")
             << name << "' collides with another record type";
    for (mlir::Type member : record.getMembers()) {
      auto converted = mlir::isa<cir::ArrayType>(member)
                           ? convertArrayStorageType(member, origin, builder)
                           : convertType(member, origin, builder);
      if (mlir::failed(converted))
        return mlir::failure();
      fieldTypes[index].push_back(*converted);
    }
  }

  // EmitC ClassOp always prints a full definition, even for an empty region;
  // there is no native tag-forward-declaration operation in the pinned dialect.
  // File-scope forwards also avoid C's parameter-list-local struct tags for
  // incomplete pointer types and allow every pointer dependency order.
  for (cir::StructType record : records)
    mlir::emitc::VerbatimOp::create(builder, origins.lookup(record)->getLoc(),
                                    "struct " + getRecordTypeName(record) +
                                        ";");

  for (auto [index, record] : llvm::enumerate(records)) {
    if (record.isIncomplete())
      continue;
    auto declaration = mlir::emitc::ClassOp::create(
        builder, origins.lookup(record)->getLoc(), getRecordTypeName(record),
        /*final_specifier=*/false, mlir::emitc::ClassType::struct_);
    mlir::OpBuilder::InsertionGuard guard(builder);
    mlir::Block *body = builder.createBlock(&declaration.getBody());
    builder.setInsertionPointToStart(body);
    for (auto [fieldIndex, type] : llvm::enumerate(fieldTypes[index]))
      mlir::emitc::FieldOp::create(builder, declaration.getLoc(),
                                   getRecordFieldName(fieldIndex), type,
                                   /*initial_value=*/mlir::Attribute{});
  }
  return mlir::success();
}

} // namespace circc::detail
