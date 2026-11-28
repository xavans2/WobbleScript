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

add_library(wobble_semantic
    Semantic/Scope.cpp
    Semantic/SemanticAnalyzer.cpp
    Semantic/Symbol.cpp
    Semantic/TypeSystem.cpp
)
target_include_directories(wobble_semantic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Semantic")
target_link_libraries(wobble_semantic PUBLIC wobble_parser)

add_library(wobble_bytecode
    Bytecode/BytecodeGenerator.cpp
    Bytecode/BytecodeReader.cpp
    Bytecode/BytecodeWriter.cpp
    Bytecode/Disassembler.cpp
    Bytecode/Opcode.cpp
)
target_include_directories(wobble_bytecode PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Bytecode")
target_link_libraries(wobble_bytecode PUBLIC wobble_semantic)

add_library(wobble_vm
    ../VM/CallFrame.cpp
    ../VM/RuntimeError.cpp
    ../VM/RuntimeValue.cpp
    ../VM/Stack.cpp
    ../VM/VM.cpp
)
target_include_directories(wobble_vm PUBLIC "${PROJECT_SOURCE_DIR}/VM")
target_link_libraries(wobble_vm PUBLIC wobble_bytecode)

add_executable(WobbleScript main.cpp)
target_link_libraries(WobbleScript PRIVATE wobble_vm)

foreach(target wobble_lexer wobble_parser wobble_semantic wobble_bytecode wobble_vm WobbleScript)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()
