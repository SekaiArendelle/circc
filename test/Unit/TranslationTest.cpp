#include "circc/Target/Cpp/CIRToCpp.h"

#include "clang/CIR/Dialect/IR/CIRDialect.h"

#include "mlir/Dialect/DLTI/DLTI.h"
#include "mlir/Dialect/EmitC/IR/EmitC.h"
#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/Diagnostics.h"
#include "mlir/IR/MLIRContext.h"
#include "mlir/IR/Verifier.h"
#include "mlir/Parser/Parser.h"

#include "llvm/ADT/APFloat.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/Support/raw_ostream.h"

#include <cstdint>
#include <string>
#include <utility>

static std::string printModule(mlir::ModuleOp sourceModule) {
  std::string text;
  llvm::raw_string_ostream output(text);
  sourceModule.print(output);
  return text;
}

struct SavedInputOperation {
  mlir::Operation *operation;
  mlir::DictionaryAttr attributes;
  mlir::Location location;
  llvm::SmallVector<mlir::Type> resultTypes;
};

struct SavedInputArgument {
  mlir::BlockArgument argument;
  mlir::Type type;
  mlir::Location location;
};

static bool checkUnchanged(mlir::ModuleOp sourceModule, bool expectSuccess) {
  std::string original = printModule(sourceModule);
  llvm::SmallVector<SavedInputOperation> saved;
  llvm::SmallVector<SavedInputArgument> arguments;
  sourceModule.walk([&](mlir::Operation *operation) {
    SavedInputOperation entry{
        operation, operation->getAttrDictionary(), operation->getLoc(), {}};
    for (mlir::Type type : operation->getResultTypes())
      entry.resultTypes.push_back(type);
    for (mlir::Region &region : operation->getRegions())
      for (mlir::Block &block : region)
        for (mlir::BlockArgument argument : block.getArguments())
          arguments.push_back(
              {argument, argument.getType(), argument.getLoc()});
    saved.push_back(std::move(entry));
  });
  constexpr clang::LangStandard::Kind standards[] = {
      clang::LangStandard::lang_c11, clang::LangStandard::lang_c17,
      clang::LangStandard::lang_c23, clang::LangStandard::lang_cxx17,
      clang::LangStandard::lang_cxx23};
  for (clang::LangStandard::Kind standard : standards) {
    std::string first;
    for (unsigned attempt = 0; attempt != 2; ++attempt) {
      std::string translated;
      llvm::raw_string_ostream output(translated);
      auto result = circc::translateToCpp(sourceModule, output, standard);
      if (mlir::succeeded(result) != expectSuccess ||
          printModule(sourceModule) != original)
        return false;
      // Compare the current walk's identities before reading any current
      // state. Never dereference a saved handle if input replacement occurred.
      llvm::SmallVector<mlir::Operation *> current;
      llvm::SmallVector<mlir::BlockArgument> currentArguments;
      sourceModule.walk([&](mlir::Operation *operation) {
        current.push_back(operation);
        for (mlir::Region &region : operation->getRegions())
          for (mlir::Block &block : region)
            for (mlir::BlockArgument argument : block.getArguments())
              currentArguments.push_back(argument);
      });
      if (current.size() != saved.size() ||
          currentArguments.size() != arguments.size())
        return false;
      for (unsigned index = 0; index != current.size(); ++index) {
        mlir::Operation *operation = current[index];
        const SavedInputOperation &entry = saved[index];
        if (operation != entry.operation ||
            operation->getAttrDictionary() != entry.attributes ||
            operation->getLoc() != entry.location ||
            operation->getNumResults() != entry.resultTypes.size())
          return false;
        for (unsigned result = 0; result != entry.resultTypes.size(); ++result)
          if (operation->getResult(result).getType() !=
              entry.resultTypes[result])
            return false;
      }
      for (unsigned index = 0; index != currentArguments.size(); ++index) {
        mlir::BlockArgument argument = currentArguments[index];
        const SavedInputArgument &entry = arguments[index];
        if (argument != entry.argument || argument.getType() != entry.type ||
            argument.getLoc() != entry.location)
          return false;
      }
      if (attempt == 0)
        first = translated;
      else if (translated != first)
        return false;
    }
  }
  return true;
}

static bool checkUnchanged(mlir::MLIRContext &context, llvm::StringRef source,
                           bool expectSuccess) {
  auto sourceModule = mlir::parseSourceString<mlir::ModuleOp>(source, &context);
  return sourceModule && checkUnchanged(*sourceModule, expectSuccess);
}

// Construct only through normal native factories. String-branch verifier gaps
// permit the malformed prefix/count cases below without disabling assertions.
static bool checkByteStringBuilderCase(mlir::MLIRContext &context,
                                       cir::ArrayType storage,
                                       mlir::Attribute initializer,
                                       bool expectSuccess) {
  mlir::OpBuilder builder(&context);
  mlir::OwningOpRef<mlir::ModuleOp> sourceModule =
      mlir::ModuleOp::create(builder.getUnknownLoc());
  builder.setInsertionPointToEnd(sourceModule->getBody());
  auto global = cir::GlobalOp::create(builder, builder.getUnknownLoc(),
                                      "string_builder", storage);
  global.setInitialValueAttr(initializer);
  return mlir::succeeded(mlir::verify(*sourceModule)) &&
         checkUnchanged(*sourceModule, expectSuccess) &&
         global.getSymType() == storage &&
         *global.getInitialValue() == initializer;
}

int main() {
  mlir::MLIRContext context;
  context.loadDialect<cir::CIRDialect, mlir::DLTIDialect,
                      mlir::emitc::EmitCDialect, mlir::LLVM::LLVMDialect>();
  mlir::ScopedDiagnosticHandler diagnostics(
      &context, [](mlir::Diagnostic &) { return mlir::success(); });

  // Success must preserve nested regions and alloca placement in the caller.
  if (!checkUnchanged(context, R"cir(
    module {
      cir.func @scoped(%value: !cir.int<s, 32>) -> !cir.int<s, 32> {
        %result = cir.scope {
          %slot = cir.alloca "slot" align(4) : !cir.ptr<!cir.int<s, 32>>
          cir.store %value, %slot : !cir.int<s, 32>, !cir.ptr<!cir.int<s, 32>>
          %loaded = cir.load %slot : !cir.ptr<!cir.int<s, 32>>, !cir.int<s, 32>
          cir.yield %loaded : !cir.int<s, 32>
        } : !cir.int<s, 32>
        cir.return %result : !cir.int<s, 32>
      }
    }
  )cir",
                      true))
    return 1;

  // A preparation failure must preserve both supported and unsupported regions.
  if (!checkUnchanged(context, R"cir(
    module {
      cir.func @unsupported() {
        cir.scope {
          %slot = cir.alloca "slot" align(4) const : !cir.ptr<!cir.int<s, 32>>
        }
        cir.return
      }
    }
  )cir",
                      false))
    return 2;

  // Failure after preparation and partial target lowering must also be safe.
  if (!checkUnchanged(context, R"cir(
    module {
      cir.func @late_failure(%value: !cir.int<s, 32>) -> !cir.int<s, 32> {
        %result = cir.scope {
          %bad = cir.add sat %value, %value : !cir.int<s, 32>
          cir.yield %bad : !cir.int<s, 32>
        } : !cir.int<s, 32>
        cir.return %result : !cir.int<s, 32>
      }
    }
  )cir",
                      false))
    return 3;

  // Preserve aliases and reference slots in the borrowed module, including a
  // slot load dominated by initialization in another block.
  if (!checkUnchanged(context, R"cir(
    !i = !cir.int<s, 32>
    !R = !cir.struct<class "R" {!i}>
    !obj = !cir.ptr<!R>
    !slot = !cir.ptr<!obj>
    module {
      cir.func @base(%self: !obj, %value: !i)
          func_info<#cir.cxx_ctor<!R, custom>> {
        %slot = cir.alloca "reference" align(8) init const : !slot
        cir.store %self, %slot : !obj, !slot
        cir.br ^initialize
      ^initialize:
        %bound = cir.load %slot : !slot, !obj
        %field = cir.get_member %bound[0] {name = "value"} : !obj -> !cir.ptr<!i>
        cir.store %value, %field : !i, !cir.ptr<!i>
        cir.return
      }
      cir.func private @complete(!obj, !i) alias(@base)
          func_info<#cir.cxx_ctor<!R, custom>>
      cir.func @construct(%value: !i) -> !i {
        %object = cir.alloca "object" align(4) init : !obj
        cir.call @complete(%object, %value) : (!obj, !i) -> ()
        %field = cir.get_member %object[0] {name = "value"} : !obj -> !cir.ptr<!i>
        %loaded = cir.load %field : !cir.ptr<!i>, !i
        cir.return %loaded : !i
      }
    }
  )cir",
                      true))
    return 4;

  // Late failure must preserve aliases and reference slots after both rewrites.
  if (!checkUnchanged(context, R"cir(
    !i = !cir.int<s, 32>
    !R = !cir.struct<class "R" {!i}>
    !obj = !cir.ptr<!R>
    !slot = !cir.ptr<!obj>
    module {
      cir.func @base(%self: !obj, %value: !i)
          func_info<#cir.cxx_ctor<!R, custom>> {
        %slot = cir.alloca "reference" align(8) init const : !slot
        cir.store %self, %slot : !obj, !slot
        cir.br ^initialize
      ^initialize:
        %bound = cir.load %slot : !slot, !obj
        %field = cir.get_member %bound[0] {name = "value"} : !obj -> !cir.ptr<!i>
        cir.store %value, %field : !i, !cir.ptr<!i>
        cir.return
      }
      cir.func private @complete(!obj, !i) alias(@base)
          func_info<#cir.cxx_ctor<!R, custom>>
      cir.func @construct(%value: !i) -> !i {
        %object = cir.alloca "object" align(4) init : !obj
        cir.call @complete(%object, %value) : (!obj, !i) -> ()
        %field = cir.get_member %object[0] {name = "value"} : !obj -> !cir.ptr<!i>
        %loaded = cir.load %field : !cir.ptr<!i>, !i
        %bad = cir.add sat %loaded, %value : !i
        cir.return %bad : !i
      }
    }
  )cir",
                      false))
    return 5;

  // A detached clone cannot preserve an ancestor's pointer index layout,
  // whether or not the translated module has a partial local specification.
  auto outer = mlir::parseSourceString<mlir::ModuleOp>(R"cir(
    module attributes {dlti.dl_spec = #dlti.dl_spec<
        !llvm.ptr = dense<[64, 64, 64, 32]> : vector<4xi64>>} {
      module @inherited {
        cir.func @stride(%base: !cir.ptr<!cir.int<s, 8>>)
            -> !cir.ptr<!cir.int<s, 8>> {
          %count = cir.const #cir.int<4294967296> : !cir.int<u, 64>
          %result = cir.ptr_stride %base, %count :
              (!cir.ptr<!cir.int<s, 8>>, !cir.int<u, 64>)
              -> !cir.ptr<!cir.int<s, 8>>
          cir.return %result : !cir.ptr<!cir.int<s, 8>>
        }
      }
      module @overlay attributes {dlti.dl_spec = #dlti.dl_spec<
          i64 = dense<64> : vector<2xi64>>} {
        cir.func @stride(%base: !cir.ptr<!cir.int<s, 8>>)
            -> !cir.ptr<!cir.int<s, 8>> {
          %count = cir.const #cir.int<4294967296> : !cir.int<u, 64>
          %result = cir.ptr_stride %base, %count :
              (!cir.ptr<!cir.int<s, 8>>, !cir.int<u, 64>)
              -> !cir.ptr<!cir.int<s, 8>>
          cir.return %result : !cir.ptr<!cir.int<s, 8>>
        }
      }
    }
  )cir",
                                                       &context);
  if (!outer)
    return 6;
  mlir::Attribute specification =
      outer->getOperation()->removeAttr("dlti.dl_spec");
  for (llvm::StringRef name : {"dlti.dl_spec", "cir.layout"}) {
    outer->getOperation()->setAttr(name, specification);
    if (mlir::failed(mlir::verify(*outer)))
      return 6;
    std::string original = printModule(*outer);
    for (mlir::ModuleOp nested : outer->getOps<mlir::ModuleOp>())
      if (!checkUnchanged(nested, false) || printModule(*outer) != original)
        return 6;
    outer->getOperation()->removeAttr(name);
  }
  if (!checkUnchanged(context, R"cir(
    module attributes {cir.layout = #dlti.dl_spec<
        i1 = dense<8> : vector<2xi64>,
        i8 = dense<8> : vector<2xi64>,
        i16 = dense<16> : vector<2xi64>,
        i32 = dense<32> : vector<2xi64>,
        i64 = dense<64> : vector<2xi64>,
        !llvm.ptr = dense<64> : vector<4xi64>>} {
      cir.func @identity(%value: !cir.ptr<!cir.int<s, 8>>)
          -> !cir.ptr<!cir.int<s, 8>> {
        cir.return %value : !cir.ptr<!cir.int<s, 8>>
      }
    }
  )cir",
                      true))
    return 7;

  // Portable spelling of 64-bit boundary constants must leave borrowed
  // attributes unchanged for local values and global initializers.
  if (!checkUnchanged(context, R"cir(
    module {
      cir.global external dso_local @minimum = #cir.int<-9223372036854775808> : !cir.int<s, 64>
      cir.global external @highbit = #cir.int<9223372036854775808> : !cir.int<u, 64>
      cir.global external @maximum = #cir.int<18446744073709551615> : !cir.int<u, 64>
      cir.func @signed_boundary() -> !cir.int<s, 64> {
        %value = cir.const #cir.int<-9223372036854775808> : !cir.int<s, 64>
        cir.return %value : !cir.int<s, 64>
      }
      cir.func @unsigned_boundary() -> !cir.int<u, 64> {
        %value = cir.const #cir.int<18446744073709551615> : !cir.int<u, 64>
        cir.return %value : !cir.int<u, 64>
      }
    }
  )cir",
                      true))
    return 8;

  // Structured switch flattening must preserve the borrowed case regions,
  // including a boundary-valued label and grouped-label fallthrough.
  if (!checkUnchanged(context, R"cir(
    !i = !cir.int<s, 64>
    module {
      cir.func @structured_switch(%selector: !i) -> !i {
        %slot = cir.alloca "result" align(8) : !cir.ptr<!i>
        cir.store %selector, %slot : !i, !cir.ptr<!i>
        cir.switch (%selector : !i) {
          cir.case (equal, [#cir.int<-9223372036854775808> : !i]) {
            %value = cir.const #cir.int<17> : !i
            cir.store %value, %slot : !i, !cir.ptr<!i>
            cir.break
          }
          cir.case (anyof, [#cir.int<0> : !i, #cir.int<1> : !i]) {
            cir.yield
          }
          cir.case (default, []) {
            %value = cir.const #cir.int<23> : !i
            cir.store %value, %slot : !i, !cir.ptr<!i>
            cir.break
          }
          cir.yield
        }
        %value = cir.load %slot : !cir.ptr<!i>, !i
        cir.return %value : !i
      }
    }
  )cir",
                      true))
    return 9;

  // Initially flat switches also normalize on a clone, preserving operands on
  // both the case and default edges in the original module.
  if (!checkUnchanged(context, R"cir(
    !i = !cir.int<s, 32>
    module {
      cir.func @flat_switch(%selector: !i, %value: !i) -> !i {
        cir.switch.flat %selector : !i, ^exit(%value : !i) [
          1: ^exit(%selector : !i)
        ]
      ^exit(%result: !i):
        cir.return %result : !i
      }
      // Generic syntax supplies the empty case-values property explicitly for
      // an initially flat default-only edge carrying a destination argument.
      cir.func @flat_default_only(%value: !i) -> !i {
        "cir.switch.flat"(%value, %value) [^exit] <{
          caseValues = [], case_operand_segments = array<i32>,
          operandSegmentSizes = array<i32: 1, 1, 0>
        }> : (!i, !i) -> ()
      ^exit(%result: !i):
        cir.return %result : !i
      }
    }
  )cir",
                      true))
    return 10;

  // Reject unsupported case ranges before invoking upstream flattening.
  if (!checkUnchanged(context, R"cir(
    !i = !cir.int<s, 32>
    module {
      cir.func @range_switch(%selector: !i) {
        cir.switch (%selector : !i) {
          cir.case (range, [#cir.int<1> : !i, #cir.int<3> : !i]) {
            cir.break
          }
          cir.yield
        }
        cir.return
      }
    }
  )cir",
                      false))
    return 11;

  // Downstream failure after switch preparation must leave the caller intact.
  if (!checkUnchanged(context, R"cir(
    !i = !cir.int<s, 32>
    module {
      cir.func @late_switch_failure(%selector: !i) -> !i {
        cir.switch (%selector : !i) {
          cir.case (default, []) {
            cir.break
          }
          cir.yield
        }
        %bad = cir.add sat %selector, %selector : !i
        cir.return %bad : !i
      }
    }
  )cir",
                      false))
    return 12;

  // The pinned flat-switch verifier does not check destination arguments.
  if (!checkUnchanged(context, R"cir(
    !i = !cir.int<s, 32>
    module {
      cir.func @invalid_switch_edge(%selector: !i) {
        cir.switch.flat %selector : !i, ^exit [1: ^argument]
      ^argument(%missing: !i):
        cir.br ^exit
      ^exit:
        cir.return
      }
    }
  )cir",
                      false))
    return 13;

  // Structured void pointers, slots, and object round trips must preserve the
  // borrowed regions and allocation placement across every output mode.
  if (!checkUnchanged(context, R"cir(
    !i = !cir.int<s, 32>
    !ip = !cir.ptr<!i>
    !vp = !cir.ptr<!cir.void>
    !vpp = !cir.ptr<!vp>
    !Forward = !cir.struct<"Forward" incomplete>
    !fp = !cir.ptr<!Forward>
    module {
      cir.func @void_round_trip(%value: !ip, %condition: !cir.bool) -> !vp {
        %result = cir.scope {
          %slot = cir.alloca "slot" align(8) : !vpp
          %erased = cir.cast bitcast %value : !ip -> !vp
          cir.store %erased, %slot : !vp, !vpp
          %loaded = cir.load %slot : !vpp, !vp
          %selected = cir.ternary(%condition, true {
            cir.yield %loaded : !vp
          }, false {
            %null = cir.const #cir.ptr<null> : !vp
            cir.yield %null : !vp
          }) : (!cir.bool) -> !vp
          %restored = cir.cast bitcast %selected : !vp -> !ip
          %again = cir.cast bitcast %restored : !ip -> !vp
          cir.yield %again : !vp
        } : !vp
        cir.return %result : !vp
      }
      cir.func @incomplete_scope(%value: !fp) -> !fp {
        %result = cir.scope {
          cir.yield %value : !fp
        } : !fp
        cir.return %result : !fp
      }
    }
  )cir",
                      true))
    return 14;

  // Failure after void-pointer preparation and partial target lowering must
  // also preserve the borrowed module across repeated translations.
  if (!checkUnchanged(context, R"cir(
    !i = !cir.int<s, 32>
    !ip = !cir.ptr<!i>
    !vp = !cir.ptr<!cir.void>
    !vpp = !cir.ptr<!vp>
    module {
      cir.func @late_void_failure(%value: !ip, %number: !i) -> !i {
        %result = cir.scope {
          %slot = cir.alloca "slot" align(8) : !vpp
          %erased = cir.cast bitcast %value : !ip -> !vp
          cir.store %erased, %slot : !vp, !vpp
          %loaded = cir.load %slot : !vpp, !vp
          cir.yield %loaded : !vp
        } : !vp
        %restored = cir.cast bitcast %result : !vp -> !ip
        %loaded = cir.load %restored : !ip, !i
        %bad = cir.add sat %loaded, %number : !i
        cir.return %bad : !i
      }
    }
  )cir",
                      false))
    return 15;

  // A1 normalization plus scope/switch preparation must affect only the clone.
  if (!checkUnchanged(context, R"cir(
    !i = !cir.int<s, 32>
    !n = !cir.int<s, 64>
    !a = !cir.array<!i x 3>
    !ap = !cir.ptr<!a>
    !ep = !cir.ptr<!i>
    module {
      cir.func @array_switch(%seed: !i, %selector: !i) -> !i {
        %result = cir.scope {
          %array = cir.alloca "cells" align(4) init : !ap
          %zero = cir.const #cir.int<0> : !n
          %two = cir.const #cir.int<2> : !n
          %first = cir.get_element %array[%zero : !n] : !ap -> !ep
          %last = cir.get_element %array[%two : !n] : !ap -> !ep
          cir.store %seed, %first : !i, !ep
          cir.store %seed, %last : !i, !ep
          cir.switch (%selector : !i) {
            cir.case (equal, [#cir.int<1> : !i]) {
              %one = cir.const #cir.int<1> : !i
              %before = cir.load %first : !ep, !i
              %after = cir.add %before, %one : !i
              cir.store %after, %first : !i, !ep
              cir.break
            }
            cir.case (default, []) {
              cir.break
            }
            cir.yield
          }
          %left = cir.load %first : !ep, !i
          %right = cir.load %last : !ep, !i
          %sum = cir.add %left, %right : !i
          cir.yield %sum : !i
        } : !i
        cir.return %result : !i
      }
    }
  )cir",
                      true))
    return 16;

  // This escape must reject before prepareArrays rewrites any GetElement.
  if (!checkUnchanged(context, R"cir(
    !i = !cir.int<s, 32>
    !n = !cir.int<s, 64>
    !a = !cir.array<!i x 3>
    !ap = !cir.ptr<!a>
    !ep = !cir.ptr<!i>
    module {
      cir.func @early_array_escape(%value: !i) -> !i {
        %result = cir.scope {
          %array = cir.alloca "cells" align(4) : !ap
          %zero = cir.const #cir.int<0> : !n
          %element = cir.get_element %array[%zero : !n] : !ap -> !ep
          cir.store %value, %element : !i, !ep
          %escape = cir.cast ptr_to_bool %array : !ap -> !cir.bool
          %loaded = cir.load %element : !ep, !i
          cir.yield %loaded : !i
        } : !i
        cir.return %result : !i
      }
    }
  )cir",
                      false))
    return 17;

  // Array normalization and switch flattening succeed before saturated add
  // fails in downstream scalar lowering. The caller keeps the original CIR.
  if (!checkUnchanged(context, R"cir(
    !i = !cir.int<s, 32>
    !n = !cir.int<s, 64>
    !a = !cir.array<!i x 3>
    !ap = !cir.ptr<!a>
    !ep = !cir.ptr<!i>
    module {
      cir.func @late_array_failure(%value: !i, %selector: !i) -> !i {
        %result = cir.scope {
          %array = cir.alloca "cells" align(4) : !ap
          %zero = cir.const #cir.int<0> : !n
          %element = cir.get_element %array[%zero : !n] : !ap -> !ep
          cir.store %value, %element : !i, !ep
          cir.switch (%selector : !i) {
            cir.case (default, []) {
              cir.store %value, %element : !i, !ep
              cir.break
            }
            cir.yield
          }
          %loaded = cir.load %element : !ep, !i
          %bad = cir.add sat %loaded, %value : !i
          cir.yield %bad : !i
        } : !i
        cir.return %result : !i
      }
    }
  )cir",
                      false))
    return 18;

  // A2 consumes both uses of one immutable synthetic backing on the clone.
  // The long suffix generates loops. An additional uninitialized straight-line
  // function uses the same aligned array type under declarations-at-top.
  if (!checkUnchanged(context, R"cir(
    !i = !cir.int<s, 32>
    !n = !cir.int<s, 64>
    !a = !cir.array<!i x 9>
    !ap = !cir.ptr<!a>
    !ep = !cir.ptr<!i>
    module {
      cir.global "private" constant cir_private @__const.shared = #cir.const_array<[#cir.int<7> : !i], trailing_zeros> : !a {alignment = 16 : i64}
      cir.func @a2_suffix() -> !i {
        %array = cir.alloca "cells" align(16) init : !ap
        %source = cir.get_global @__const.shared : !ap
        cir.copy %source align(16) to %array align(16) : !ap
        %eight = cir.const #cir.int<8> : !n
        %last = cir.get_element %array[%eight : !n] : !ap -> !ep
        %loaded = cir.load %last : !ep, !i
        cir.return %loaded : !i
      }
      cir.func @a2_shared() -> !i {
        %array = cir.alloca "other" align(16) init : !ap
        %source = cir.get_global @__const.shared : !ap
        cir.copy %source to %array : !ap
        %zero = cir.const #cir.int<0> : !n
        %first = cir.get_element %array[%zero : !n] : !ap -> !ep
        %loaded = cir.load %first : !ep, !i
        cir.return %loaded : !i
      }
      cir.func @a2_straight() {
        %array = cir.alloca "straight" align(16) : !ap
        cir.return
      }
    }
  )cir",
                      true))
    return 19;

  // A legitimate copy must not conceal a separate address use of its backing.
  if (!checkUnchanged(context, R"cir(
    !i = !cir.int<s, 32>
    !a = !cir.array<!i x 4>
    !ap = !cir.ptr<!a>
    !ep = !cir.ptr<!i>
    module {
      cir.global "private" constant cir_private @__const.escaping = #cir.zero : !a
      cir.func @a2_backing_escape() {
        %array = cir.alloca "cells" align(16) init : !ap
        %source = cir.get_global @__const.escaping : !ap
        cir.copy %source to %array : !ap
        %escape = cir.cast array_to_ptrdecay %source : !ap -> !ep
        cir.return
      }
    }
  )cir",
                      false))
    return 20;

  // Preparation consumes the cloned backing before scalar lowering fails.
  // Repeat failure in all five standards must retain the caller's copy and
  // its source symbol, rather than leaving a partially normalized module.
  if (!checkUnchanged(context, R"cir(
    !i = !cir.int<s, 32>
    !n = !cir.int<s, 64>
    !a = !cir.array<!i x 9>
    !ap = !cir.ptr<!a>
    !ep = !cir.ptr<!i>
    module {
      cir.global "private" constant cir_private @__const.late = #cir.zero : !a
      cir.func @a2_late(%seed: !i) -> !i {
        %array = cir.alloca "cells" align(16) init : !ap
        %source = cir.get_global @__const.late : !ap
        cir.copy %source to %array : !ap
        %zero = cir.const #cir.int<0> : !n
        %first = cir.get_element %array[%zero : !n] : !ap -> !ep
        %loaded = cir.load %first : !ep, !i
        %bad = cir.add sat %loaded, %seed : !i
        cir.return %bad : !i
      }
    }
  )cir",
                      false))
    return 21;

  // The pinned ConstArrayAttr verifier accepts this wrong scalar element type.
  if (!checkUnchanged(context, R"cir(
    module {
      cir.global external @a2_mistyped = #cir.const_array<[#cir.fp<1.000000e+00> : !cir.float], trailing_zeros> : !cir.array<!cir.int<s, 32> x 4>
    }
  )cir",
                      false))
    return 22;

  // A1 storage admits this extent; an initializer-copy byte count cannot be
  // represented by the pinned CopyOp's unsigned return type.
  if (!checkUnchanged(context, R"cir(
    !a = !cir.array<!cir.int<u, 8> x 4294967296>
    !ap = !cir.ptr<!a>
    module {
      cir.global "private" constant cir_private @__const.too_large = #cir.zero : !a
      cir.func @a2_copy_overflow() {
        %array = cir.alloca "large" align(1) init : !ap
        %source = cir.get_global @__const.too_large : !ap
        cir.copy %source to %array : !ap
        cir.return
      }
    }
  )cir",
                      false))
    return 23;

  // Module metadata lies outside the region visited by getSymbolUses. It must
  // prevent consumption even though the ordinary GetGlobal/copy chain is valid.
  if (!checkUnchanged(context, R"cir(
    !a = !cir.array<!cir.int<s, 32> x 4>
    !ap = !cir.ptr<!a>
    module attributes {a2.keep = @__const.hidden} {
      cir.global "private" constant cir_private @__const.hidden = #cir.zero : !a
      cir.func @a2_hidden_reference() {
        %array = cir.alloca "cells" align(16) init : !ap
        %source = cir.get_global @__const.hidden : !ap
        cir.copy %source to %array : !ap
        cir.return
      }
    }
  )cir",
                      false))
    return 24;

  // Finite checking must also cover FP attributes installed through the API.
  // These are well-formed native attrs, so constructing them does not rely on
  // disabling MLIR's assertion-build attribute construction verification.
  {
    auto sourceModule = mlir::parseSourceString<mlir::ModuleOp>(R"cir(
      module {
        cir.global external @a2_nonfinite = #cir.zero : !cir.array<!cir.float x 4>
      }
    )cir",
                                                                &context);
    if (!sourceModule)
      return 25;
    auto global = sourceModule->lookupSymbol<cir::GlobalOp>("a2_nonfinite");
    auto array = mlir::cast<cir::ArrayType>(global.getSymType());
    mlir::Builder builder(&context);
    const llvm::APFloat values[] = {
        llvm::APFloat::getInf(llvm::APFloat::IEEEsingle()),
        llvm::APFloat::getNaN(llvm::APFloat::IEEEsingle())};
    for (const llvm::APFloat &value : values) {
      auto attribute = cir::ConstArrayAttr::get(
          array,
          builder.getArrayAttr(
              {cir::FPAttr::get(array.getElementType(), value)}),
          3);
      global.setInitialValueAttr(attribute);
      if (!checkUnchanged(*sourceModule, false) ||
          *global.getInitialValue() != attribute)
        return 25;
    }
  }

  // The last representable uint32 byte count has an enormous implicit suffix
  // but needs constant-size generated loop IR. This is translation-only API
  // coverage: it never allocates or executes the emitted array object.
  if (!checkUnchanged(context, R"cir(
    !a = !cir.array<!cir.int<u, 8> x 4294967295>
    !ap = !cir.ptr<!a>
    module {
      cir.global "private" constant cir_private @__const.maximum = #cir.zero : !a
      cir.func @a2_copy_maximum() {
        %array = cir.alloca "large" align(1) init : !ap
        %source = cir.get_global @__const.maximum : !ap
        cir.copy %source to %array : !ap
        cir.return
      }
    }
  )cir",
                      true))
    return 26;

  // The native global verifier trusts aggregate initializer types, and the
  // custom printer derives its displayed type from the initializer. Check the
  // actual stored type and attr as well as serialization after each failure.
  {
    auto sourceModule = mlir::parseSourceString<mlir::ModuleOp>(R"cir(
      module {
        cir.global external @a2_mismatched = #cir.zero : !cir.array<!cir.int<s, 32> x 4>
      }
    )cir",
                                                                &context);
    if (!sourceModule)
      return 27;
    auto global = sourceModule->lookupSymbol<cir::GlobalOp>("a2_mismatched");
    auto storageType = mlir::cast<cir::ArrayType>(global.getSymType());
    auto initializerType = cir::ArrayType::get(storageType.getElementType(), 5);
    mlir::Builder builder(&context);
    const mlir::Attribute initializers[] = {
        cir::ConstArrayAttr::get(
            initializerType,
            builder.getArrayAttr(
                {cir::IntAttr::get(storageType.getElementType(), int64_t{1}),
                 cir::IntAttr::get(storageType.getElementType(), int64_t{2})}),
            3),
        cir::ZeroAttr::get(initializerType)};
    for (mlir::Attribute initializer : initializers) {
      global.setInitialValueAttr(initializer);
      if (mlir::failed(mlir::verify(*sourceModule)) ||
          !checkUnchanged(*sourceModule, false) ||
          global.getSymType() != storageType ||
          *global.getInitialValue() != initializer)
        return 27;
    }
  }

  // Empty modules remain valid under the stronger ownership checks.
  if (!checkUnchanged(context, "module {}", true))
    return 28;

  // Retained byte storage: retained storage, signed/unsigned high bytes,
  // embedded NUL, zero/empty prefixes, unused storage/addresses, and name
  // collisions. Pointer identity must additionally be checked by the parent's
  // semantic fixtures; these API checks establish determinism and borrowed
  // ownership.
  if (!checkUnchanged(context, R"cir(
    !s = !cir.int<s, 8>
    !u = !cir.int<u, 8>
    !a = !cir.array<!s x 7>
    !ap = !cir.ptr<!a>
    !ep = !cir.ptr<!s>
    module {
      cir.global external @circc_string_0 = #cir.int<9> : !s
      cir.global "private" constant cir_private dso_local @".str" = #cir.const_array<"\80\FF\00\C3\A9" : !cir.array<!s x 5>, trailing_zeros> : !a {alignment = 1 : i64}
      cir.global "private" constant cir_private @".str.2" = #cir.zero : !cir.array<!s x 1>
      cir.global "private" constant cir_private @".str.3" = #cir.const_array<"\80\FF\00\C3\A9" : !cir.array<!s x 5>, trailing_zeros> : !a
      cir.global "private" constant cir_private @".str.4" = #cir.const_array<"" : !cir.array<!u x 0>, trailing_zeros> : !cir.array<!u x 2>
      cir.global "private" constant cir_private @".str.5" = #cir.const_array<"\80\FF\C3\A9" : !cir.array<!u x 4>> : !cir.array<!u x 4>
      cir.global "private" constant cir_private @__const.string_local = #cir.const_array<"\80\00B" : !cir.array<!s x 3>, trailing_zeros> : !cir.array<!s x 20> {alignment = 1 : i64}
      cir.func @circc_string_1() {
        cir.return
      }
      cir.func @string_local() -> !s {
        %array = cir.alloca "bytes" align(16) init : !cir.ptr<!cir.array<!s x 20>>
        %source = cir.get_global @__const.string_local : !cir.ptr<!cir.array<!s x 20>>
        cir.copy %source to %array align(16) : !cir.ptr<!cir.array<!s x 20>>
        %zero = cir.const #cir.int<0> : !cir.int<s, 64>
        %first = cir.get_element %array[%zero : !cir.int<s, 64>] : !cir.ptr<!cir.array<!s x 20>> -> !ep
        %value = cir.load %first : !ep, !s
        cir.return %value : !s
      }
      cir.func @string_first() -> !ep {
        %a = cir.get_global @".str" : !ap
        %b = cir.get_global @".str" : !ap
        %unused = cir.get_global @".str.2" : !cir.ptr<!cir.array<!s x 1>>
        %value = cir.cast array_to_ptrdecay %a : !ap -> !ep
        cir.return %value : !ep
      }
      cir.func @string_again() -> !ep {
        %a = cir.get_global @".str" : !ap
        %value = cir.cast array_to_ptrdecay %a : !ap -> !ep
        cir.return %value : !ep
      }
      cir.func @string_other() -> !ep {
        %a = cir.get_global @".str.3" : !ap
        %zero = cir.const #cir.int<0> : !cir.int<s, 64>
        %value = cir.get_element %a[%zero : !cir.int<s, 64>] : !ap -> !ep
        cir.return %value : !ep
      }
    }
  )cir",
                      true))
    return 28;

  // Reserve constructor aliases even after object preparation erases them.
  {
    auto sourceModule = mlir::parseSourceString<mlir::ModuleOp>(R"cir(
      !s = !cir.int<s, 8>
      !i = !cir.int<s, 32>
      !R = !cir.struct<class "StringAlias" {!i}>
      !obj = !cir.ptr<!R>
      module {
        cir.global "private" constant cir_private @".str" = #cir.const_array<"ab" : !cir.array<!s x 2>, trailing_zeros> : !cir.array<!s x 3>
        cir.func @string_alias_base(%self: !obj)
            func_info<#cir.cxx_ctor<!R, custom>> {
          cir.return
        }
        cir.func private @circc_string_0(!obj) alias(@string_alias_base)
            func_info<#cir.cxx_ctor<!R, custom>>
      }
    )cir",
                                                                &context);
    if (!sourceModule || mlir::failed(mlir::verify(*sourceModule)))
      return 28;
    auto literal = sourceModule->lookupSymbol<cir::GlobalOp>(".str");
    auto attributes = literal->getAttrDictionary();
    std::string original = printModule(*sourceModule);
    if (!checkUnchanged(*sourceModule, true))
      return 28;
    std::string translated;
    llvm::raw_string_ostream output(translated);
    if (mlir::failed(circc::translateToCpp(*sourceModule, output,
                                           clang::LangStandard::lang_cxx23)) ||
        printModule(*sourceModule) != original ||
        translated.find("circc_string_1") == std::string::npos ||
        translated.find("circc_string_0") != std::string::npos ||
        translated.find(".str") != std::string::npos)
      return 28;
    auto current = sourceModule->lookupSymbol<cir::GlobalOp>(".str");
    if (!current || current.getOperation() != literal.getOperation() ||
        current->getAttrDictionary() != attributes)
      return 28;
  }

  // Byte-string attributes: only native-verifier-admissible attributes
  // constructed with normal factories. No assertion switches or raw storage
  // mutation. Large extents here are translation-only: never
  // compile/allocate/run them.
  {
    auto s8 = cir::IntType::get(&context, 8, true);
    auto u8 = cir::IntType::get(&context, 8, false);
    auto s16 = cir::IntType::get(&context, 16, true);
    auto bit8 = cir::IntType::get(&context, 8, true, true);
    auto storage = cir::ArrayType::get(s8, 4);
    auto prefix = cir::ArrayType::get(s8, 2);
    auto otherStorage = cir::ArrayType::get(s8, 5);
    auto large = cir::ArrayType::get(s8, uint64_t{2147483649});
    auto allZero = cir::ArrayType::get(u8, uint64_t{4294967296});
    auto narrowing = cir::ArrayType::get(s8, uint64_t{4294967297});
    auto empty = cir::ArrayType::get(s8, 0);
    auto bits = cir::ArrayType::get(bit8, 4);
    auto raw = mlir::StringAttr::get(llvm::StringRef("\x80\xff", 2), prefix);
    auto noBytes = mlir::StringAttr::get("", empty);
    struct Case {
      cir::ArrayType storage;
      mlir::Attribute initializer;
      bool success;
    };
    const Case cases[] = {
        {cir::ArrayType::get(u8, 2),
         cir::ConstArrayAttr::get(
             cir::ArrayType::get(u8, 2),
             mlir::StringAttr::get(llvm::StringRef("\x80\xff", 2),
                                   cir::ArrayType::get(u8, 2)),
             0),
         true},
        {storage, cir::ConstArrayAttr::get(storage, raw, 2), true},
        {storage, cir::ConstArrayAttr::get(storage, raw, 0), false},
        {storage, cir::ConstArrayAttr::get(storage, raw, 3), false},
        {storage, cir::ConstArrayAttr::get(storage, raw, -1), false},
        {storage, cir::ConstArrayAttr::get(storage, raw, -2147483647 - 1),
         false},
        {storage,
         cir::ConstArrayAttr::get(
             storage, mlir::StringAttr::get("ab", cir::ArrayType::get(s8, 3)),
             2),
         false},
        {storage,
         cir::ConstArrayAttr::get(
             storage, mlir::StringAttr::get("ab", cir::ArrayType::get(u8, 2)),
             2),
         false},
        {storage,
         cir::ConstArrayAttr::get(storage, mlir::StringAttr::get("ab", s8), 2),
         false},
        {storage,
         cir::ConstArrayAttr::get(
             storage, mlir::StringAttr::get("ab", cir::ArrayType::get(s16, 2)),
             2),
         false},
        {storage,
         cir::ConstArrayAttr::get(
             storage, mlir::StringAttr::get("ab", cir::ArrayType::get(bit8, 2)),
             2),
         false},
        {storage,
         cir::ConstArrayAttr::get(storage,
                                  mlir::StringAttr::get(&context, "ab"), 2),
         false},
        {cir::ArrayType::get(s8, 1),
         cir::ConstArrayAttr::get(cir::ArrayType::get(s8, 1), raw, 0), false},
        {storage, cir::ConstArrayAttr::get(otherStorage, raw, 3), false},
        {storage, cir::ZeroAttr::get(otherStorage), false},
        // A sum-only test would accept 6 + (-1) == 5.
        {otherStorage,
         cir::ConstArrayAttr::get(
             otherStorage,
             mlir::StringAttr::get("abcdef", cir::ArrayType::get(s8, 6)), -1),
         false},
        // N=2^32+1 must not narrow to one and match M=1/Z=0.
        {narrowing,
         cir::ConstArrayAttr::get(
             narrowing, mlir::StringAttr::get("A", cir::ArrayType::get(s8, 1)),
             0),
         false},
        {empty, cir::ConstArrayAttr::get(empty, noBytes, 0), false},
        {bits,
         cir::ConstArrayAttr::get(
             bits, mlir::StringAttr::get("ab", cir::ArrayType::get(bit8, 2)),
             2),
         false},
        {storage, cir::ConstArrayAttr::get(storage, noBytes, 4), true},
        {large, cir::ConstArrayAttr::get(large, raw, 2147483647), true},
        {allZero, cir::ZeroAttr::get(allZero), true},
        {cir::ArrayType::get(u8, uint64_t{1} << 63),
         cir::ZeroAttr::get(cir::ArrayType::get(u8, uint64_t{1} << 63)), false},
    };
    for (const Case &entry : cases)
      if (!checkByteStringBuilderCase(context, entry.storage, entry.initializer,
                                      entry.success))
        return 29;
    // A non-byte outer StringAttr fails native verification, so use the normal
    // checked factory and require null. Never manufacture it with unchecked
    // storage or assertion-disabled get() merely to reach project lowering.
    mlir::Builder builder(&context);
    auto nonByte = cir::ArrayType::get(s16, 2);
    if (cir::ConstArrayAttr::getChecked(builder.getUnknownLoc(), nonByte,
                                        mlir::StringAttr::get("ab", nonByte),
                                        0))
      return 29;
  }

  // Reference traversal and late failure: early root/location/scope failures
  // and a late failure after retained-name normalization must preserve the
  // actual borrowed IR.
  {
    auto sourceModule = mlir::parseSourceString<mlir::ModuleOp>(R"cir(
      !s = !cir.int<s, 8>
      !i = !cir.int<s, 32>
      !a = !cir.array<!s x 3>
      !ap = !cir.ptr<!a>
      module {
        cir.global "private" constant cir_private dso_local @".str" = #cir.const_array<"ab" : !cir.array<!s x 2>, trailing_zeros> : !a
        cir.func @string_failure_sites(%value: !i) {
          %address = cir.get_global @".str" : !ap
          cir.return
        }
      }
    )cir",
                                                                &context);
    if (!sourceModule)
      return 30;
    std::string original = printModule(*sourceModule);
    for (unsigned site = 0; site != 7; ++site) {
      mlir::OwningOpRef<mlir::ModuleOp> malformed = sourceModule->clone();
      auto function =
          malformed->lookupSymbol<cir::FuncOp>("string_failure_sites");
      auto reference = mlir::FlatSymbolRefAttr::get(&context, ".str");
      auto location = mlir::FusedLoc::get({mlir::UnknownLoc::get(&context)},
                                          reference, &context);
      if (site == 0) {
        malformed->getOperation()->setAttr("strings_reference", reference);
      } else if (site == 1) {
        function->setLoc(location);
      } else if (site == 2) {
        function.getBody().front().getArgument(0).setLoc(location);
      } else if (site == 3) {
        mlir::OpBuilder builder(&context);
        builder.setInsertionPointToEnd(malformed->getBody());
        builder.insert(
            mlir::ModuleOp::create(builder.getUnknownLoc(), "nested"));
      } else if (site == 4) {
        malformed->getOperation()->setLoc(location);
      } else if (site == 5) {
        function.getBody().front().front().setLoc(location);
      } else {
        mlir::Builder builder(&context);
        function->setAttr("strings_reference",
                          builder.getDictionaryAttr({builder.getNamedAttr(
                              "chain", builder.getArrayAttr({reference}))}));
      }
      if (!checkUnchanged(*malformed, false) ||
          printModule(*sourceModule) != original)
        return 30;
    }
  }
  // Consume a cloned backing and rename a cloned literal before scalar failure.
  if (!checkUnchanged(context, R"cir(
    !s = !cir.int<s, 8>
    !i = !cir.int<s, 32>
    !n = !cir.int<s, 64>
    !a = !cir.array<!s x 5>
    !ap = !cir.ptr<!a>
    !sp = !cir.ptr<!s>
    module {
      cir.global "private" constant cir_private dso_local @".str" = #cir.const_array<"ab" : !cir.array<!s x 2>, trailing_zeros> : !cir.array<!s x 3>
      cir.global "private" constant cir_private @__const.string_late = #cir.const_array<"\80\FF\C3\A9" : !cir.array<!s x 4>, trailing_zeros> : !a
      cir.func @string_late_failure(%value: !i) -> !i {
        %array = cir.alloca "cells" align(1) init : !ap
        %source = cir.get_global @__const.string_late : !ap
        cir.copy %source to %array : !ap
        %address = cir.get_global @".str" : !cir.ptr<!cir.array<!s x 3>>
        %pointer = cir.cast array_to_ptrdecay %address : !cir.ptr<!cir.array<!s x 3>> -> !sp
        %zero = cir.const #cir.int<0> : !n
        %first = cir.get_element %array[%zero : !n] : !ap -> !sp
        %byte = cir.load %first : !sp, !s
        %wide = cir.cast integral %byte : !s -> !i
        %bad = cir.add sat %wide, %value : !i
        cir.return %bad : !i
      }
    }
  )cir",
                      false))
    return 30;

  return 0;
}
