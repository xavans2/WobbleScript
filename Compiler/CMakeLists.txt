add_library(wobble_lexer
    Lexer/Lexer.cpp
    Lexer/Token.cpp
)
target_include_directories(wobble_lexer PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Lexer")

add_library(wobble_parser
    Parser/AST.cpp
    Parser/ASTPrinter.cpp
    Parser/Parser.cpp
)
target_include_directories(wobble_parser PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Parser")
target_link_libraries(wobble_parser PUBLIC wobble_lexer)

add_library(wobble_diagnostics
    Diagnostics/Diagnostic.cpp
)

add_library(wobble_modules
    Modules/ImportResolver.cpp
)
target_include_directories(wobble_modules PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Modules")
target_link_libraries(wobble_modules PUBLIC wobble_parser wobble_diagnostics)
target_include_directories(wobble_diagnostics PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Diagnostics")

add_library(wobble_documentation
    Documentation/DocumentationGenerator.cpp
)
target_include_directories(wobble_documentation PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Documentation")
target_link_libraries(wobble_documentation PUBLIC wobble_parser wobble_standard_library)

add_library(wobble_formatter
    Formatter/Formatter.cpp
)
target_include_directories(wobble_formatter PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Formatter")
target_link_libraries(wobble_formatter PUBLIC wobble_lexer)

add_library(wobble_packages
    Packages/PackageManager.cpp
    Packages/SemVer.cpp
)
target_include_directories(wobble_packages PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Packages")
target_compile_definitions(wobble_packages PRIVATE WOBBLESCRIPT_VERSION="${PROJECT_VERSION}")

add_library(wobble_standard_library
    ../Library/StandardLibrary.cpp
)
target_include_directories(wobble_standard_library PUBLIC "${PROJECT_SOURCE_DIR}/Library")

add_library(wobble_gpu
    ../Runtime/Gpu/ComputeRHI.cpp
)
target_include_directories(wobble_gpu PUBLIC "${PROJECT_SOURCE_DIR}")
if(APPLE)
    enable_language(OBJCXX)
    target_sources(wobble_gpu PRIVATE ../Runtime/Gpu/MetalComputeRHI.mm)
    set_source_files_properties(../Runtime/Gpu/MetalComputeRHI.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    find_library(METAL_FRAMEWORK Metal REQUIRED)
    find_library(FOUNDATION_FRAMEWORK Foundation REQUIRED)
    target_link_libraries(wobble_gpu PUBLIC ${METAL_FRAMEWORK} ${FOUNDATION_FRAMEWORK})
endif()

add_library(wobble_semantic
    Semantic/Scope.cpp
    Semantic/SemanticAnalyzer.cpp
    Semantic/Symbol.cpp
    Semantic/TypeSystem.cpp
)
target_include_directories(wobble_semantic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Semantic")
target_link_libraries(wobble_semantic PUBLIC wobble_parser wobble_standard_library wobble_diagnostics wobble_modules)

add_library(wobble_bytecode
    Bytecode/BytecodeGenerator.cpp
    Bytecode/BytecodeReader.cpp
    Bytecode/BytecodeWriter.cpp
    Bytecode/Disassembler.cpp
    Bytecode/Opcode.cpp
)
target_include_directories(wobble_bytecode PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Bytecode")
target_link_libraries(wobble_bytecode PUBLIC wobble_semantic)

add_library(wobble_optimizer
    Optimizer/BytecodeOptimizer.cpp
)
target_include_directories(wobble_optimizer PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Optimizer")
target_link_libraries(wobble_optimizer PUBLIC wobble_bytecode)

add_library(wobble_vm
    ../VM/CallFrame.cpp
    ../VM/Concurrency/ExecutionScheduler.cpp
    ../VM/RuntimeError.cpp
    ../VM/RuntimeValue.cpp
    ../VM/Debugger/Debugger.cpp
    ../VM/Debugger/DebuggerCLI.cpp
    ../VM/Debugger/ExpressionEvaluator.cpp
    ../VM/Memory/MemoryManager.cpp
    ../VM/Profiler/Profiler.cpp
    ../Runtime/Input/InputManager.cpp
    ../Runtime/HDI/HardwareDeviceInterface.cpp
    ../VM/Stack.cpp
    ../VM/VM.cpp
)
target_include_directories(wobble_vm PUBLIC "${PROJECT_SOURCE_DIR}/VM")
find_package(Threads REQUIRED)
target_link_libraries(wobble_vm PUBLIC wobble_bytecode Threads::Threads)
find_package(SDL2 QUIET CONFIG)
if(TARGET SDL2::SDL2)
    target_link_libraries(wobble_vm PRIVATE SDL2::SDL2)
    target_compile_definitions(wobble_vm PRIVATE WOBBLE_HAS_SDL2=1)
elseif(TARGET SDL2::SDL2-static)
    target_link_libraries(wobble_vm PRIVATE SDL2::SDL2-static)
    target_compile_definitions(wobble_vm PRIVATE WOBBLE_HAS_SDL2=1)
else()
    message(WARNING "SDL2 was not found; InputManager compiles with its injectable no-device backend.")
endif()

add_executable(WobbleScript main.cpp)
target_link_libraries(WobbleScript PRIVATE wobble_vm wobble_optimizer wobble_packages wobble_documentation wobble_formatter)
target_compile_definitions(WobbleScript PRIVATE
    WOBBLESCRIPT_VERSION="${PROJECT_VERSION}"
    WOBBLESCRIPT_SOURCE_TEMPLATE_DIR="${PROJECT_SOURCE_DIR}/Templates")

foreach(target wobble_lexer wobble_parser wobble_diagnostics wobble_modules wobble_documentation wobble_formatter wobble_packages wobble_standard_library wobble_gpu wobble_semantic wobble_bytecode wobble_optimizer wobble_vm WobbleScript)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()
