#include "Lexer.hpp"

#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace
{
int failures = 0;
int assertions = 0;

void expect(const bool condition, const std::string& message)
{
    ++assertions;
    if (!condition)
    {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

std::vector<wobble::Token> lex(const std::string& source,
                               const std::string& filename = "Test.wbs")
{
    return wobble::Lexer(source, filename).tokenize();
}

void expectTypes(const std::string& source, const std::vector<wobble::TokenType>& expected,
                 const std::string& testName)
{
    const auto tokens = lex(source);
    expect(tokens.size() == expected.size() + 1, testName + ": token count");
    if (tokens.size() != expected.size() + 1)
    {
        return;
    }
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        expect(tokens[index].type == expected[index],
               testName + ": token type at index " + std::to_string(index));
    }
    expect(tokens.back().type == wobble::TokenType::Eof, testName + ": EOF token");
}

void expectLexerError(const std::string& source, const std::string& expectedText,
                      const std::string& testName)
{
    try
    {
        static_cast<void>(lex(source, "Broken.wbs"));
        expect(false, testName + ": expected LexerError");
    }
    catch (const wobble::LexerError& error)
    {
        expect(std::string(error.what()).find(expectedText) != std::string::npos,
               testName + ": error message should contain '" + expectedText + "'");
        expect(error.filename() == "Broken.wbs", testName + ": filename propagation");
    }
}

void testKeywordsAndIdentifiers()
{
    const std::vector<wobble::TokenType> expected{
        wobble::TokenType::Namespace, wobble::TokenType::Class, wobble::TokenType::Func,
        wobble::TokenType::Void, wobble::TokenType::Int, wobble::TokenType::FloatType,
        wobble::TokenType::Double, wobble::TokenType::Bool, wobble::TokenType::StringType,
        wobble::TokenType::CharType, wobble::TokenType::True, wobble::TokenType::False,
        wobble::TokenType::Const, wobble::TokenType::If, wobble::TokenType::Else,
        wobble::TokenType::While, wobble::TokenType::For, wobble::TokenType::Break,
        wobble::TokenType::Continue, wobble::TokenType::Return, wobble::TokenType::Public,
        wobble::TokenType::Private, wobble::TokenType::New, wobble::TokenType::Identifier,
        wobble::TokenType::Identifier, wobble::TokenType::Identifier,
    };
    expectTypes("namespace class func void int float double bool string char true false "
                "const if else while for break continue return public private new "
                "health Health HEALTH",
                expected, "keywords and case-sensitive identifiers");
}

void testNumbers()
{
    const auto tokens = lex("10 0 999999 3.14 0.5 100.0 123. .123");
    const std::vector<wobble::TokenType> expected{
        wobble::TokenType::Integer, wobble::TokenType::Integer, wobble::TokenType::Integer,
        wobble::TokenType::FloatLiteral, wobble::TokenType::FloatLiteral,
        wobble::TokenType::FloatLiteral, wobble::TokenType::Integer,
        wobble::TokenType::Dot, wobble::TokenType::Dot, wobble::TokenType::Integer,
    };
    expect(tokens.size() == expected.size() + 1, "numbers: token count");
    if (tokens.size() == expected.size() + 1)
    {
        for (std::size_t index = 0; index < expected.size(); ++index)
        {
            expect(tokens[index].type == expected[index], "numbers: token type");
        }
        expect(tokens[3].value == "3.14", "float preserves source spelling");
    }
}

void testStringsAndCharacters()
{
    const auto strings = lex(R"("Xavis" "Hello\nWorld" "C:\\Games\\Wobble" "\t\r\"\'")");
    expect(strings.size() == 5, "strings: token count including EOF");
    if (strings.size() == 5)
    {
        expect(strings[0].value == "Xavis", "plain string value");
        expect(strings[1].value == "Hello\nWorld", "newline escape decoding");
        expect(strings[2].value == "C:\\Games\\Wobble", "backslash escape decoding");
        expect(strings[3].value == "\t\r\"'", "all string escapes decoding");
    }

    const auto characters = lex(R"('A' '\n' '\'' '\\')");
    expect(characters.size() == 5, "characters: token count including EOF");
    if (characters.size() == 5)
    {
        expect(characters[0].value == "A", "plain character value");
        expect(characters[1].value == "\n", "character escape decoding");
        expect(characters[2].value == "'", "escaped quote decoding");
        expect(characters[3].value == "\\", "escaped backslash decoding");
        for (std::size_t index = 0; index < 4; ++index)
        {
            expect(characters[index].type == wobble::TokenType::CharLiteral,
                   "character literal token type");
        }
    }
}

void testOperatorsAndSymbols()
{
    expectTypes("+ - * / % = += -= *= /= == != > < >= <= && || ! ++ --",
        {wobble::TokenType::Plus, wobble::TokenType::Minus, wobble::TokenType::Multiply,
         wobble::TokenType::Divide, wobble::TokenType::Modulo, wobble::TokenType::Assign,
         wobble::TokenType::PlusAssign, wobble::TokenType::MinusAssign,
         wobble::TokenType::MultiplyAssign, wobble::TokenType::DivideAssign,
         wobble::TokenType::Equal, wobble::TokenType::NotEqual, wobble::TokenType::Greater,
         wobble::TokenType::Less, wobble::TokenType::GreaterEqual, wobble::TokenType::LessEqual,
         wobble::TokenType::And, wobble::TokenType::Or, wobble::TokenType::Not,
         wobble::TokenType::Increment, wobble::TokenType::Decrement}, "operators");
    expectTypes("( ) { } [ ] ; , .",
        {wobble::TokenType::LeftParen, wobble::TokenType::RightParen,
         wobble::TokenType::LeftBrace, wobble::TokenType::RightBrace,
         wobble::TokenType::LeftBracket, wobble::TokenType::RightBracket,
         wobble::TokenType::Semicolon, wobble::TokenType::Comma, wobble::TokenType::Dot},
         "symbols");
}

void testCommentsAndLocations()
{
    const auto tokens = lex("alpha // one-line\n/* block\n comment */ beta\r\n\tgamma");
    expect(tokens.size() == 4, "comments: only identifiers and EOF remain");
    if (tokens.size() == 4)
    {
        expect(tokens[0].value == "alpha" && tokens[0].line == 1 && tokens[0].column == 1,
               "first token source location");
        expect(tokens[1].value == "beta" && tokens[1].line == 3 && tokens[1].column == 13,
               "token after block comment source location");
        expect(tokens[2].value == "gamma" && tokens[2].line == 4 && tokens[2].column == 2,
               "CRLF and tab location tracking");
        expect(tokens[0].filename == "Test.wbs", "token filename propagation");
        expect(tokens[3].type == wobble::TokenType::Eof && tokens[3].line == 4 &&
               tokens[3].column == 7, "EOF location");
    }
    const auto empty = lex("");
    expect(empty.size() == 1 && empty[0].type == wobble::TokenType::Eof &&
           empty[0].line == 1 && empty[0].column == 1, "empty input EOF");

    const auto unicode = lex("\"é\" value");
    expect(unicode.size() == 3 && unicode[1].column == 5,
           "UTF-8 source columns count characters rather than bytes");
}

void testErrors()
{
    expectLexerError("@", "Invalid character '@'", "invalid character");
    expectLexerError("\"open", "Unterminated string literal", "unterminated string");
    expectLexerError("'open", "Unterminated character literal", "unterminated character");
    expectLexerError("''", "exactly one character", "empty character literal");
    expectLexerError("'ab'", "exactly one character", "multi-character literal");
    expectLexerError(R"("\q")", "Unsupported escape sequence", "unsupported escape");
    expectLexerError("/* open", "Unterminated multiline comment", "unterminated comment");

    try
    {
        static_cast<void>(lex("\n  @", "Position.wbs"));
        expect(false, "invalid character location: expected error");
    }
    catch (const wobble::LexerError& error)
    {
        expect(error.line() == 2 && error.column() == 3, "invalid character line and column");
        expect(std::string(error.what()).find("File: Position.wbs") != std::string::npos,
               "error includes filename");
    }
}

void testTokenFormatting()
{
    const auto tokens = lex("int health = 100;");
    expect(tokens[0].toString() == "INT('int') at Test.wbs:1:1", "token debug formatting");
    expect(tokens[3].toString() == "INTEGER('100') at Test.wbs:1:14", "literal debug formatting");
}
} // namespace

int main()
{
    testKeywordsAndIdentifiers();
    testNumbers();
    testStringsAndCharacters();
    testOperatorsAndSymbols();
    testCommentsAndLocations();
    testErrors();
    testTokenFormatting();

    if (failures != 0)
    {
        std::cerr << failures << " of " << assertions << " assertions failed.\n";
        return 1;
    }
    std::cout << "All " << assertions << " lexer assertions passed.\n";
    return 0;
}
