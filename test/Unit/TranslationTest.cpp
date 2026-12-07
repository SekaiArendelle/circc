#include "circc/Target/Cpp/CIRToCpp.h"

#include "clang/CIR/Dialect/IR/CIRDialect.h"

#include "mlir/Dialect/EmitC/IR/EmitC.h"
#include "mlir/IR/Diagnostics.h"
#include "mlir/IR/MLIRContext.h"
#include "mlir/Parser/Parser.h"

#include "llvm/Support/raw_ostream.h"

#include <string>

static std::string printModule(mlir::ModuleOp sourceModule) {
  std::string text;
  llvm::raw_string_ostream output(text);
  sourceModule.print(output);
  return text;
}

static bool checkUnchanged(mlir::MLIRContext &context, llvm::StringRef source,
                           bool expectSuccess) {
  auto sourceModule = mlir::parseSourceString<mlir::ModuleOp>(source, &context);
  if (!sourceModule)
    return false;
  std::string original = printModule(*sourceModule);
  std::string first;
  for (unsigned attempt = 0; attempt != 2; ++attempt) {
    std::string translated;
    llvm::raw_string_ostream output(translated);
    auto result = circc::translateToCpp(*sourceModule, output,
                                        clang::LangStandard::lang_cxx23);
    if (mlir::succeeded(result) != expectSuccess ||
        printModule(*sourceModule) != original)
      return false;
    if (attempt == 0)
      first = translated;
    else if (translated != first)
      return false;
  }
  return true;
}

int main() {
  mlir::MLIRContext context;
  context.loadDialect<cir::CIRDialect, mlir::emitc::EmitCDialect>();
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
  return 0;
}
