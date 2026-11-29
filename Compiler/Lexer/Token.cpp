#include "Token.hpp"

#include <iomanip>
#include <sstream>

namespace wobble
{
const char* tokenTypeName(const TokenType type) noexcept
{
    switch (type)
    {
    case TokenType::Integer: return "INTEGER";
    case TokenType::FloatLiteral: return "FLOAT";
    case TokenType::StringLiteral: return "STRING";
    case TokenType::CharLiteral: return "CHAR";
    case TokenType::Identifier: return "IDENTIFIER";
    case TokenType::Namespace: return "NAMESPACE";
    case TokenType::Using: return "USING";
    case TokenType::Import: return "IMPORT";
    case TokenType::As: return "AS";
    case TokenType::Class: return "CLASS";
    case TokenType::Func: return "FUNC";
    case TokenType::Void: return "VOID";
    case TokenType::Int: return "INT";
    case TokenType::FloatType: return "FLOAT_TYPE";
    case TokenType::Double: return "DOUBLE";
    case TokenType::Bool: return "BOOL";
    case TokenType::StringType: return "STRING_TYPE";
    case TokenType::CharType: return "CHAR_TYPE";
    case TokenType::True: return "TRUE";
    case TokenType::False: return "FALSE";
    case TokenType::Const: return "CONST";
    case TokenType::If: return "IF";
    case TokenType::Else: return "ELSE";
    case TokenType::While: return "WHILE";
    case TokenType::For: return "FOR";
    case TokenType::Break: return "BREAK";
    case TokenType::Continue: return "CONTINUE";
    case TokenType::Return: return "RETURN";
    case TokenType::Public: return "PUBLIC";
    case TokenType::Private: return "PRIVATE";
    case TokenType::New: return "NEW";
    case TokenType::Delete: return "DELETE";
    case TokenType::Plus: return "PLUS";
    case TokenType::Minus: return "MINUS";
    case TokenType::Multiply: return "MULTIPLY";
    case TokenType::Divide: return "DIVIDE";
    case TokenType::Modulo: return "MODULO";
    case TokenType::Assign: return "EQUALS";
    case TokenType::PlusAssign: return "PLUS_EQUALS";
    case TokenType::MinusAssign: return "MINUS_EQUALS";
    case TokenType::MultiplyAssign: return "MULTIPLY_EQUALS";
    case TokenType::DivideAssign: return "DIVIDE_EQUALS";
    case TokenType::Equal: return "EQUAL_EQUAL";
    case TokenType::NotEqual: return "NOT_EQUAL";
    case TokenType::Greater: return "GREATER";
    case TokenType::Less: return "LESS";
    case TokenType::GreaterEqual: return "GREATER_EQUAL";
    case TokenType::LessEqual: return "LESS_EQUAL";
    case TokenType::And: return "AND";
    case TokenType::Or: return "OR";
    case TokenType::Not: return "NOT";
    case TokenType::Increment: return "INCREMENT";
    case TokenType::Decrement: return "DECREMENT";
    case TokenType::Arrow: return "ARROW";
    case TokenType::LeftParen: return "LEFT_PAREN";
    case TokenType::RightParen: return "RIGHT_PAREN";
    case TokenType::LeftBrace: return "LEFT_BRACE";
    case TokenType::RightBrace: return "RIGHT_BRACE";
    case TokenType::LeftBracket: return "LEFT_BRACKET";
    case TokenType::RightBracket: return "RIGHT_BRACKET";
    case TokenType::Semicolon: return "SEMICOLON";
    case TokenType::Comma: return "COMMA";
    case TokenType::Dot: return "DOT";
    case TokenType::DocumentationComment: return "DOC_COMMENT";
    case TokenType::Eof: return "EOF";
    }
    return "UNKNOWN";
}

namespace
{
std::string escapeForDisplay(const std::string& value)
{
    std::ostringstream escaped;
    for (const unsigned char character : value)
    {
        switch (character)
        {
        case '\\': escaped << "\\\\"; break;
        case '\n': escaped << "\\n"; break;
        case '\r': escaped << "\\r"; break;
        case '\t': escaped << "\\t"; break;
        case '\'': escaped << "\\'"; break;
        default:
            if (character < 0x20U || character == 0x7fU)
            {
                escaped << "\\x" << std::hex << std::setw(2) << std::setfill('0')
                        << static_cast<unsigned int>(character) << std::dec;
            }
            else
            {
                escaped << static_cast<char>(character);
            }
            break;
        }
    }
    return escaped.str();
}
} // namespace

std::string Token::toString() const
{
    std::ostringstream formatted;
    formatted << tokenTypeName(type) << "('" << escapeForDisplay(value) << "') at ";
    formatted << (filename.empty() ? "<source>" : filename);
    formatted << ':' << line << ':' << column;
    return formatted.str();
}
} // namespace wobble
