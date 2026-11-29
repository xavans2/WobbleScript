add_executable(LexerTests LexerTests.cpp)
target_link_libraries(LexerTests PRIVATE wobble_lexer)

add_executable(ParserTests ParserTests.cpp)
target_link_libraries(ParserTests PRIVATE wobble_parser)

add_executable(SemanticTests SemanticTests.cpp)
target_link_libraries(SemanticTests PRIVATE wobble_semantic)

add_executable(BytecodeTests BytecodeTests.cpp)
target_link_libraries(BytecodeTests PRIVATE wobble_bytecode)
target_include_directories(BytecodeTests PRIVATE "${PROJECT_SOURCE_DIR}/Compiler")

add_executable(VMTests VMTests.cpp)
target_link_libraries(VMTests PRIVATE wobble_vm)
target_include_directories(VMTests PRIVATE "${PROJECT_SOURCE_DIR}/Compiler" "${PROJECT_SOURCE_DIR}")

add_executable(ConcurrencyTests ConcurrencyTests.cpp)
target_link_libraries(ConcurrencyTests PRIVATE wobble_vm)
target_include_directories(ConcurrencyTests PRIVATE "${PROJECT_SOURCE_DIR}/Compiler" "${PROJECT_SOURCE_DIR}")

add_executable(ConcurrencyBenchmark EXCLUDE_FROM_ALL ConcurrencyBenchmark.cpp)
target_link_libraries(ConcurrencyBenchmark PRIVATE wobble_vm)
target_include_directories(ConcurrencyBenchmark PRIVATE "${PROJECT_SOURCE_DIR}/Compiler" "${PROJECT_SOURCE_DIR}")

add_executable(ModuleTests ModuleTests.cpp)
target_link_libraries(ModuleTests PRIVATE wobble_modules)
target_include_directories(ModuleTests PRIVATE "${PROJECT_SOURCE_DIR}/Compiler")

add_executable(PackageTests PackageTests.cpp)
target_link_libraries(PackageTests PRIVATE wobble_packages)

add_executable(DebuggerTests DebuggerTests.cpp)
target_link_libraries(DebuggerTests PRIVATE wobble_vm)
target_include_directories(DebuggerTests PRIVATE "${PROJECT_SOURCE_DIR}/Compiler" "${PROJECT_SOURCE_DIR}")

add_executable(OptimizerTests OptimizerTests.cpp)
target_link_libraries(OptimizerTests PRIVATE wobble_vm wobble_optimizer)
target_include_directories(OptimizerTests PRIVATE "${PROJECT_SOURCE_DIR}/Compiler" "${PROJECT_SOURCE_DIR}")

add_executable(DocumentationTests DocumentationTests.cpp)
target_link_libraries(DocumentationTests PRIVATE wobble_documentation)
target_include_directories(DocumentationTests PRIVATE "${PROJECT_SOURCE_DIR}/Compiler")

add_executable(FormatterTests FormatterTests.cpp)
target_link_libraries(FormatterTests PRIVATE wobble_formatter wobble_parser)

add_executable(DebuggerBenchmark EXCLUDE_FROM_ALL DebuggerBenchmark.cpp)
target_link_libraries(DebuggerBenchmark PRIVATE wobble_vm)
target_include_directories(DebuggerBenchmark PRIVATE "${PROJECT_SOURCE_DIR}/Compiler" "${PROJECT_SOURCE_DIR}")

add_executable(OptimizerBenchmark EXCLUDE_FROM_ALL OptimizerBenchmark.cpp)
target_link_libraries(OptimizerBenchmark PRIVATE wobble_vm wobble_optimizer)
target_include_directories(OptimizerBenchmark PRIVATE "${PROJECT_SOURCE_DIR}/Compiler" "${PROJECT_SOURCE_DIR}")

if(MSVC)
    target_compile_options(LexerTests PRIVATE /W4 /permissive-)
    target_compile_options(ParserTests PRIVATE /W4 /permissive-)
    target_compile_options(SemanticTests PRIVATE /W4 /permissive-)
    target_compile_options(BytecodeTests PRIVATE /W4 /permissive-)
    target_compile_options(VMTests PRIVATE /W4 /permissive-)
    target_compile_options(ConcurrencyTests PRIVATE /W4 /permissive-)
    target_compile_options(ConcurrencyBenchmark PRIVATE /W4 /permissive-)
    target_compile_options(ModuleTests PRIVATE /W4 /permissive-)
    target_compile_options(PackageTests PRIVATE /W4 /permissive-)
    target_compile_options(DebuggerTests PRIVATE /W4 /permissive-)
    target_compile_options(OptimizerTests PRIVATE /W4 /permissive-)
    target_compile_options(DocumentationTests PRIVATE /W4 /permissive-)
    target_compile_options(FormatterTests PRIVATE /W4 /permissive-)
    target_compile_options(DebuggerBenchmark PRIVATE /W4 /permissive-)
    target_compile_options(OptimizerBenchmark PRIVATE /W4 /permissive-)
else()
    target_compile_options(LexerTests PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(ParserTests PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(SemanticTests PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(BytecodeTests PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(VMTests PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(ConcurrencyTests PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(ConcurrencyBenchmark PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(ModuleTests PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(PackageTests PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(DebuggerTests PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(OptimizerTests PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(DocumentationTests PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(FormatterTests PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(DebuggerBenchmark PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(OptimizerBenchmark PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_test(NAME LexerTests COMMAND LexerTests)
add_test(NAME ParserTests COMMAND ParserTests)
add_test(NAME SemanticTests COMMAND SemanticTests)
add_test(NAME BytecodeTests COMMAND BytecodeTests)
add_test(NAME VMTests COMMAND VMTests)
add_test(NAME ConcurrencyTests COMMAND ConcurrencyTests)
add_test(NAME ModuleTests COMMAND ModuleTests)
add_test(NAME PackageTests COMMAND PackageTests)
add_test(NAME PackageManagerIntegration COMMAND "${CMAKE_COMMAND}"
    "-DWOBBLESCRIPT=$<TARGET_FILE:WobbleScript>"
    "-DTEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/package-manager-integration"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/PackageManagerIntegration.cmake")
add_test(NAME DebuggerTests COMMAND DebuggerTests)
add_test(NAME OptimizerTests COMMAND OptimizerTests)
add_test(NAME DocumentationTests COMMAND DocumentationTests)
add_test(NAME FormatterTests COMMAND FormatterTests)
add_test(NAME DocumentationCli COMMAND "${CMAKE_COMMAND}"
    "-DWOBBLESCRIPT=$<TARGET_FILE:WobbleScript>"
    "-DTEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/documentation-cli"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/DocumentationCli.cmake")
add_test(NAME CliSmoke COMMAND "${CMAKE_COMMAND}"
    "-DWOBBLESCRIPT=$<TARGET_FILE:WobbleScript>"
    "-DTEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/cli-smoke"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/CliSmoke.cmake")
