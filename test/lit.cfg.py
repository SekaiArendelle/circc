import os

import lit.formats
from lit.llvm import llvm_config
from lit.llvm.subst import ToolSubst


config.name = "circc"
config.test_format = lit.formats.ShTest(not llvm_config.use_lit_shell)
config.suffixes = [".test", ".cir"]
config.excludes = ["Inputs"]
config.test_source_root = os.path.dirname(__file__)
config.test_exec_root = config.circc_test_exec_root

llvm_config.with_environment(
    "PATH", os.path.dirname(config.circc_cxx_compiler), append_path=True
)

llvm_config.add_tool_substitutions(
    [
        ToolSubst("FileCheck"),
        ToolSubst("not"),
        ToolSubst("%circc", command=os.path.join(config.circc_tools_dir, "circc")),
        ToolSubst(
            "%api_test", command=os.path.join(config.circc_tools_dir, "circc-api-test")
        ),
    ],
    [config.llvm_tools_dir],
)

config.substitutions.append(("%clangxx", config.circc_cxx_compiler))

# Source-to-CIR tests use the optional locally built frontend.
frontend = os.path.join(config.circc_tools_dir, "clang")
if os.path.isfile(frontend) or os.path.isfile(frontend + ".exe"):
    config.available_features.add("cir-frontend")
    config.substitutions.append(("%clang_cir", frontend))
