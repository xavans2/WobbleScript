#include "Lexer.hpp"

#include <string>
#include <unordered_map>
#include <utility>

namespace wobble
{
namespace
{
const std::unordered_map<std::string, TokenType> keywords{
    {"namespace", TokenType::Namespace}, {"using", TokenType::Using},
    {"import", TokenType::Import}, {"as", TokenType::As}, {"class", TokenType::Class},
    {"func", TokenType::Func}, {"void", TokenType::Void},
    {"int", TokenType::Int}, {"float", TokenType::FloatType},
    {"double", TokenType::Double}, {"bool", TokenType::Bool},
    {"string", TokenType::StringType}, {"char", TokenType::CharType},
    {"true", TokenType::True}, {"false", TokenType::False},
    {"const", TokenType::Const}, {"if", TokenType::If},
    {"else", TokenType::Else}, {"while", TokenType::While},
    {"for", TokenType::For}, {"break", TokenType::Break},
    {"continue", TokenType::Continue}, {"return", TokenType::Return},
    {"public", TokenType::Public}, {"private", TokenType::Private},
    {"new", TokenType::New}, {"delete", TokenType::Delete},
};

const std::unordered_map<std::string, TokenType> twoCharacterTokens{
    {"+=", TokenType::PlusAssign}, {"-=", TokenType::MinusAssign},
    {"*=", TokenType::MultiplyAssign}, {"/=", TokenType::DivideAssign},
    {"==", TokenType::Equal}, {"!=", TokenType::NotEqual},
    {">=", TokenType::GreaterEqual}, {"<=", TokenType::LessEqual},
    {"&&", TokenType::And}, {"||", TokenType::Or},
    {"++", TokenType::Increment}, {"--", TokenType::Decrement},
    {"->", TokenType::Arrow},
};

bool isAsciiDigit(const char character) noexcept
{
    return character >= '0' && character <= '9';
}

bool isIdentifierStart(const char character) noexcept
{
    return (character >= 'a' && character <= 'z') ||
           (character >= 'A' && character <= 'Z') || character == '_';
}

bool isIdentifierPart(const char character) noexcept
{
    return isIdentifierStart(character) || isAsciiDigit(character);
}

bool isWhitespace(const char character) noexcept
{
    return character == ' ' || character == '\t' || character == '\r' ||
           character == '\n' || character == '\f' || character == '\v';
}

bool isUtf8ContinuationByte(const unsigned char byte) noexcept
{
    return (byte & 0xc0U) == 0x80U;
}

std::size_t utf8CharacterCount(const std::string& value) noexcept
{
    std::size_t count = 0;
    for (const unsigned char byte : value)
    {
        if (!isUtf8ContinuationByte(byte))
        {
            ++count;
        }
    }
    return count;
}
} // namespace

LexerError::LexerError(std::string description, std::string filename,
                       const std::size_t line, const std::size_t column)
    : std::runtime_error(formatMessage(description, filename, line, column)),
      description_(std::move(description)), filename_(std::move(filename)),
      line_(line), column_(column)
{
}

std::string LexerError::formatMessage(const std::string& description,
                                     const std::string& filename,
                                     const std::size_t line,
                                     const std::size_t column)
{
    std::string message = "Lexer Error:\n" + description;
    if (!filename.empty())
    {
        message += "\n\nFile: " + filename;
    }
    message += "\nLine: " + std::to_string(line);
    message += "\nColumn: " + std::to_string(column);
    return message;
}

Lexer::Lexer(std::string source, std::string filename)
    : source_(std::move(source)), filename_(std::move(filename))
{
}

std::vector<Token> Lexer::tokenize()
{
    std::vector<Token> tokens;
    while (!atEnd())
    {
        skipWhitespaceAndComments();
        if (!atEnd())
        {
            if (peek() == '/' && peek(1) == '/' && peek(2) == '/')
            {
                const auto startLine = line_;
                const auto startColumn = column_;
                advance(); advance(); advance();
                if (peek() == ' ') advance();
                std::string text;
                while (!atEnd() && peek() != '\r' && peek() != '\n') text += advance();
                addToken(tokens, TokenType::DocumentationComment, std::move(text), startLine, startColumn);
            }
            else scanToken(tokens);
        }
    }
    addToken(tokens, TokenType::Eof, "", line_, column_);
    return tokens;
}

bool Lexer::atEnd() const noexcept
{
    return current_ >= source_.size();
}

char Lexer::peek(const std::size_t offset) const noexcept
{
    const std::size_t index = current_ + offset;
    return index >= source_.size() ? '\0' : source_[index];
}

char Lexer::advance()
{
    const char character = source_[current_++];
    if (character == '\r')
    {
        ++line_;
        column_ = 1;
        previousWasCarriageReturn_ = true;
    }
    else if (character == '\n')
    {
        if (!previousWasCarriageReturn_)
        {
            ++line_;
        }
        column_ = 1;
        previousWasCarriageReturn_ = false;
    }
    else
    {
        if (!isUtf8ContinuationByte(static_cast<unsigned char>(character)))
        {
            ++column_;
        }
        previousWasCarriageReturn_ = false;
    }
    return character;
}

void Lexer::skipWhitespaceAndComments()
{
    bool skipped = true;
    while (skipped && !atEnd())
    {
        skipped = false;
        while (!atEnd() && isWhitespace(peek()))
        {
            advance();
            skipped = true;
        }

        if (peek() == '/' && peek(1) == '/' && peek(2) == '/')
        {
            return;
        }
        if (peek() == '/' && peek(1) == '/')
        {
            advance();
            advance();
            while (!atEnd() && peek() != '\r' && peek() != '\n')
            {
                advance();
            }
            skipped = true;
        }
        else if (peek() == '/' && peek(1) == '*')
        {
            const std::size_t commentLine = line_;
            const std::size_t commentColumn = column_;
            advance();
            advance();
            bool terminated = false;
            while (!atEnd())
            {
                if (peek() == '*' && peek(1) == '/')
                {
                    advance();
                    advance();
                    terminated = true;
                    break;
                }
                advance();
            }
            if (!terminated)
            {
                fail("Unterminated multiline comment", commentLine, commentColumn);
            }
            skipped = true;
        }
    }
}

void Lexer::scanToken(std::vector<Token>& tokens)
{
    const std::size_t startLine = line_;
    const std::size_t startColumn = column_;
    const char character = peek();

    if (isAsciiDigit(character))
    {
        scanNumber(tokens, startLine, startColumn);
        return;
    }
    if (isIdentifierStart(character))
    {
        scanIdentifier(tokens, startLine, startColumn);
        return;
    }
    if (character == '"')
    {
        scanString(tokens, startLine, startColumn);
        return;
    }
    if (character == '\'')
    {
        scanCharacter(tokens, startLine, startColumn);
        return;
    }

    const std::string pair{character, peek(1)};
    const auto pairToken = twoCharacterTokens.find(pair);
    if (pairToken != twoCharacterTokens.end())
    {
        advance();
        advance();
        addToken(tokens, pairToken->second, pair, startLine, startColumn);
        return;
    }

    advance();
    switch (character)
    {
    case '+': addToken(tokens, TokenType::Plus, "+", startLine, startColumn); return;
    case '-': addToken(tokens, TokenType::Minus, "-", startLine, startColumn); return;
    case '*': addToken(tokens, TokenType::Multiply, "*", startLine, startColumn); return;
    case '/': addToken(tokens, TokenType::Divide, "/", startLine, startColumn); return;
    case '%': addToken(tokens, TokenType::Modulo, "%", startLine, startColumn); return;
    case '=': addToken(tokens, TokenType::Assign, "=", startLine, startColumn); return;
    case '>': addToken(tokens, TokenType::Greater, ">", startLine, startColumn); return;
    case '<': addToken(tokens, TokenType::Less, "<", startLine, startColumn); return;
    case '!': addToken(tokens, TokenType::Not, "!", startLine, startColumn); return;
    case '(': addToken(tokens, TokenType::LeftParen, "(", startLine, startColumn); return;
    case ')': addToken(tokens, TokenType::RightParen, ")", startLine, startColumn); return;
    case '{': addToken(tokens, TokenType::LeftBrace, "{", startLine, startColumn); return;
    case '}': addToken(tokens, TokenType::RightBrace, "}", startLine, startColumn); return;
    case '[': addToken(tokens, TokenType::LeftBracket, "[", startLine, startColumn); return;
    case ']': addToken(tokens, TokenType::RightBracket, "]", startLine, startColumn); return;
    case ';': addToken(tokens, TokenType::Semicolon, ";", startLine, startColumn); return;
    case ',': addToken(tokens, TokenType::Comma, ",", startLine, startColumn); return;
    case '.': addToken(tokens, TokenType::Dot, ".", startLine, startColumn); return;
    default:
        fail(std::string("Invalid character '") + character + "'", startLine, startColumn);
    }
}

void Lexer::scanNumber(std::vector<Token>& tokens,
                       const std::size_t startLine, const std::size_t startColumn)
{
    const std::size_t start = current_;
    while (isAsciiDigit(peek()))
    {
        advance();
    }

    bool isFloat = false;
    if (peek() == '.' && isAsciiDigit(peek(1)))
    {
        isFloat = true;
        advance();
        while (isAsciiDigit(peek()))
        {
            advance();
        }
    }

    addToken(tokens, isFloat ? TokenType::FloatLiteral : TokenType::Integer,
             source_.substr(start, current_ - start), startLine, startColumn);
}

void Lexer::scanIdentifier(std::vector<Token>& tokens,
                           const std::size_t startLine, const std::size_t startColumn)
{
    const std::size_t start = current_;
    advance();
    while (isIdentifierPart(peek()))
    {
        advance();
    }

    std::string value = source_.substr(start, current_ - start);
    const auto keyword = keywords.find(value);
    addToken(tokens, keyword == keywords.end() ? TokenType::Identifier : keyword->second,
             std::move(value), startLine, startColumn);
}

void Lexer::scanString(std::vector<Token>& tokens,
                       const std::size_t startLine, const std::size_t startColumn)
{
    advance();
    std::string value;
    while (!atEnd())
    {
        if (peek() == '"')
        {
            advance();
            addToken(tokens, TokenType::StringLiteral, std::move(value), startLine, startColumn);
            return;
        }
        if (peek() == '\r' || peek() == '\n')
        {
            fail("Unterminated string literal", startLine, startColumn);
        }
        if (peek() == '\\')
        {
            advance();
            value.push_back(decodeEscape(startLine, startColumn));
        }
        else
        {
            value.push_back(advance());
        }
    }
    fail("Unterminated string literal", startLine, startColumn);
}

void Lexer::scanCharacter(std::vector<Token>& tokens,
                          const std::size_t startLine, const std::size_t startColumn)
{
    advance();
    std::string value;
    while (!atEnd() && peek() != '\'')
    {
        if (peek() == '\r' || peek() == '\n')
        {
            fail("Unterminated character literal", startLine, startColumn);
        }
        if (peek() == '\\')
        {
            advance();
            value.push_back(decodeEscape(startLine, startColumn));
        }
        else
        {
            value.push_back(advance());
        }
    }

    if (atEnd())
    {
        fail("Unterminated character literal", startLine, startColumn);
    }
    advance();
    if (utf8CharacterCount(value) != 1)
    {
        fail("Character literal must contain exactly one character", startLine, startColumn);
    }
    addToken(tokens, TokenType::CharLiteral, std::move(value), startLine, startColumn);
}

char Lexer::decodeEscape(const std::size_t line, const std::size_t column)
{
    if (atEnd())
    {
        fail("Unterminated escape sequence", line, column);
    }
    const char escaped = advance();
    switch (escaped)
    {
    case 'n': return '\n';
    case 't': return '\t';
    case 'r': return '\r';
    case '\\': return '\\';
    case '"': return '"';
    case '\'': return '\'';
    default:
        fail(std::string("Unsupported escape sequence \\") + escaped, line, column);
    }
}

void Lexer::addToken(std::vector<Token>& tokens, const TokenType type,
                     std::string value, const std::size_t line, const std::size_t column) const
{
    tokens.push_back(Token{type, std::move(value), filename_, line, column});
}

void Lexer::fail(const std::string& description,
                 const std::size_t line, const std::size_t column) const
{
    throw LexerError(description, filename_, line, column);
}
} // namespace wobble
