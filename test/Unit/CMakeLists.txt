set(LLVM_LINK_COMPONENTS Support)

add_llvm_executable(circc-api-test
  TranslationTest.cpp
)

target_link_libraries(circc-api-test PRIVATE
  CIRCCToCpp
  MLIRCIR
  MLIREmitCDialect
  MLIRParser
)
