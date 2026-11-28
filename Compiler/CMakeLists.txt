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

add_executable(WobbleScript main.cpp)
target_link_libraries(WobbleScript PRIVATE wobble_parser)

foreach(target wobble_lexer wobble_parser WobbleScript)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()
