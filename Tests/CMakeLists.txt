add_executable(LexerTests LexerTests.cpp)
target_link_libraries(LexerTests PRIVATE wobble_lexer)

add_executable(ParserTests ParserTests.cpp)
target_link_libraries(ParserTests PRIVATE wobble_parser)

if(MSVC)
    target_compile_options(LexerTests PRIVATE /W4 /permissive-)
    target_compile_options(ParserTests PRIVATE /W4 /permissive-)
else()
    target_compile_options(LexerTests PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(ParserTests PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_test(NAME LexerTests COMMAND LexerTests)
add_test(NAME ParserTests COMMAND ParserTests)
