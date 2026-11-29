#include "Formatter.hpp"

#include "../Lexer/Lexer.hpp"

#include <algorithm>
#include <cctype>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace wobble
{
namespace
{
struct Piece
{
    std::size_t offset = 0;
    TokenType type = TokenType::Eof;
    std::string text;
    bool comment = false;
    bool lineComment = false;
};

bool continuation(const unsigned char c) { return (c & 0xc0U) == 0x80U; }
bool identifierLike(const TokenType t)
{
    return t == TokenType::Identifier || t == TokenType::Integer || t == TokenType::FloatLiteral ||
           t == TokenType::StringLiteral || t == TokenType::CharLiteral || t == TokenType::True ||
           t == TokenType::False || t == TokenType::Namespace || t == TokenType::Using ||
           t == TokenType::Import || t == TokenType::As || t == TokenType::Class ||
           t == TokenType::Func || t == TokenType::Void || t == TokenType::Int ||
           t == TokenType::FloatType || t == TokenType::Double || t == TokenType::Bool ||
           t == TokenType::StringType || t == TokenType::CharType || t == TokenType::Const ||
           t == TokenType::If || t == TokenType::Else || t == TokenType::While || t == TokenType::For ||
           t == TokenType::Break || t == TokenType::Continue || t == TokenType::Return ||
           t == TokenType::Public || t == TokenType::Private || t == TokenType::New || t == TokenType::Delete;
}
std::string quote(const std::string& value, const char delimiter)
{
    std::string result(1, delimiter);
    for (const char c : value)
    {
        switch (c)
        {
        case '\\': result += "\\\\"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        case '\t': result += "\\t"; break;
        default:
            if (c == delimiter) result.push_back('\\');
            result.push_back(c);
        }
    }
    result.push_back(delimiter);
    return result;
}
std::string tokenText(const Token& token)
{
    if (token.type == TokenType::StringLiteral) return quote(token.value, '"');
    if (token.type == TokenType::CharLiteral) return quote(token.value, '\'');
    return token.value;
}
std::size_t byteOffset(const std::string& source, const std::size_t targetLine, const std::size_t targetColumn)
{
    std::size_t line = 1, column = 1;
    for (std::size_t i = 0; i < source.size(); ++i)
    {
        if (line == targetLine && column == targetColumn) return i;
        const unsigned char c = static_cast<unsigned char>(source[i]);
        if (source[i] == '\n') { ++line; column = 1; }
        else if (!continuation(c)) ++column;
    }
    return source.size();
}
std::vector<Piece> lexPieces(const std::string& source, const std::vector<Token>& tokens)
{
    std::vector<Piece> pieces;
    for (const auto& token : tokens)
    {
        if (token.type == TokenType::Eof || token.type == TokenType::DocumentationComment) continue;
        pieces.push_back({byteOffset(source, token.line, token.column), token.type, tokenText(token), false, false});
    }
    bool inString = false, inChar = false, escaped = false;
    for (std::size_t i = 0; i < source.size(); ++i)
    {
        const char c = source[i];
        if (inString || inChar)
        {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if ((inString && c == '"') || (inChar && c == '\'')) { inString = false; inChar = false; }
            continue;
        }
        if (c == '"') { inString = true; continue; }
        if (c == '\'') { inChar = true; continue; }
        if (c == '/' && i + 1 < source.size() && source[i + 1] == '/')
        {
            const auto end = source.find_first_of("\r\n", i);
            const auto length = (end == std::string::npos ? source.size() : end) - i;
            pieces.push_back({i, TokenType::Eof, source.substr(i, length), true, true});
            i += length - 1;
        }
        else if (c == '/' && i + 1 < source.size() && source[i + 1] == '*')
        {
            const auto end = source.find("*/", i + 2);
            const auto after = end == std::string::npos ? source.size() : end + 2;
            pieces.push_back({i, TokenType::Eof, source.substr(i, after - i), true, false});
            i = after - 1;
        }
    }
    std::stable_sort(pieces.begin(), pieces.end(), [](const Piece& a, const Piece& b) { return a.offset < b.offset; });
    return pieces;
}
bool isOperator(const TokenType t)
{
    return t == TokenType::Assign || t == TokenType::PlusAssign || t == TokenType::MinusAssign ||
           t == TokenType::MultiplyAssign || t == TokenType::DivideAssign || t == TokenType::Equal ||
           t == TokenType::NotEqual || t == TokenType::Greater || t == TokenType::Less ||
           t == TokenType::GreaterEqual || t == TokenType::LessEqual || t == TokenType::And ||
           t == TokenType::Or || t == TokenType::Plus || t == TokenType::Minus || t == TokenType::Multiply ||
           t == TokenType::Divide || t == TokenType::Modulo || t == TokenType::Arrow;
}
bool declarationStart(const TokenType t)
{
    return t == TokenType::Namespace || t == TokenType::Class || t == TokenType::Func ||
           t == TokenType::Void || t == TokenType::Int || t == TokenType::FloatType ||
           t == TokenType::Double || t == TokenType::Bool || t == TokenType::StringType ||
           t == TokenType::CharType || t == TokenType::Const || t == TokenType::Public ||
           t == TokenType::Private;
}
std::string indent(const FormatterOptions& options, const std::size_t depth)
{
    if (options.indentStyle == IndentStyle::Tabs) return std::string(depth, '\t');
    return std::string(depth * options.indentWidth, ' ');
}
bool wordLike(const Piece* piece) { return piece && !piece->comment && identifierLike(piece->type); }
std::string sortDirectiveLines(const std::string& text)
{
    std::istringstream input(text);
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(input, line)) lines.push_back(line);
    const std::regex directive(R"(^([ \t]*)(using|import)\s+.+;[ \t]*$)");
    for (std::size_t i = 0; i < lines.size();)
    {
        std::smatch first;
        if (!std::regex_match(lines[i], first, directive)) { ++i; continue; }
        const auto kind = first[2].str();
        const auto indentation = first[1].str();
        std::size_t end = i + 1;
        while (end < lines.size())
        {
            std::smatch next;
            if (!std::regex_match(lines[end], next, directive) || next[2].str() != kind || next[1].str() != indentation) break;
            ++end;
        }
        if (end - i > 1) std::stable_sort(lines.begin() + static_cast<std::ptrdiff_t>(i),
                                           lines.begin() + static_cast<std::ptrdiff_t>(end));
        i = end;
    }
    std::string result;
    for (const auto& value : lines) { result += value; result.push_back('\n'); }
    if (!text.empty() && text.back() != '\n' && !result.empty()) result.pop_back();
    return result;
}
}

FormatResult Formatter::format(const std::string& source, const std::string& filename,
                               const FormatterOptions& options)
{
    FormatResult result;
    if (options.indentWidth == 0 || options.indentWidth > 16)
    { result.errors.push_back("indentWidth must be between 1 and 16."); return result; }
    if (options.maxLineLength < 40 || options.maxLineLength > 1000)
    { result.errors.push_back("maxLineLength must be between 40 and 1000."); return result; }
    if (options.baseIndent > 100)
    { result.errors.push_back("baseIndent must not exceed 100 indentation levels."); return result; }

    std::vector<Token> tokens;
    try { tokens = Lexer(source, filename).tokenize(); }
    catch (const LexerError& error) { result.errors.push_back(error.what()); return result; }
    auto pieces = lexPieces(source, tokens);
    std::string output;
    std::size_t depth = options.baseIndent, parenDepth = 0, bracketDepth = 0;
    bool atLineStart = true;
    const Piece* previous = nullptr;
    auto newline = [&]
    {
        while (!output.empty() && output.back() == ' ') output.pop_back();
        if (!output.empty() && output.back() != '\n') output.push_back('\n');
        atLineStart = true;
    };
    auto ensureIndent = [&]
    {
        if (atLineStart) { output += indent(options, depth); atLineStart = false; }
    };
    auto ensureSpace = [&]
    {
        ensureIndent();
        if (!output.empty() && output.back() != ' ' && output.back() != '\n' && output.back() != '\t') output.push_back(' ');
    };
    auto append = [&](const std::string& value)
    {
        ensureIndent(); output += value;
    };

    for (std::size_t index = 0; index < pieces.size(); ++index)
    {
        const Piece& piece = pieces[index];
        const Piece* next = index + 1 < pieces.size() ? &pieces[index + 1] : nullptr;
        if (piece.comment)
        {
            if (piece.lineComment)
            {
                if (!atLineStart) ensureSpace();
                append(piece.text);
                newline();
            }
            else
            {
                if (!atLineStart) newline();
                std::istringstream lines(piece.text);
                std::string line;
                while (std::getline(lines, line)) { append(line); newline(); }
                if (piece.text.find('\n') == std::string::npos && piece.text.find('\r') == std::string::npos) { /* newline already emitted */ }
            }
            previous = &piece;
            continue;
        }

        const auto type = piece.type;
        if (options.blankLineBetweenDeclarations && depth == 0 && atLineStart && previous &&
            (previous->type == TokenType::Semicolon || previous->type == TokenType::RightBrace) &&
            declarationStart(type) && type != TokenType::Using && type != TokenType::Import && !output.empty())
            output.push_back('\n');
        if (type == TokenType::RightBrace)
        {
            if (!atLineStart) newline();
            if (depth > options.baseIndent) --depth;
            append("}");
            const bool followedByElse = next && !next->comment && next->type == TokenType::Else;
            const bool followedBySemicolon = next && !next->comment && next->type == TokenType::Semicolon;
            if (followedByElse) ensureSpace();
            else if (followedBySemicolon) { /* keep compact: } ; is not a grammar construct here */ }
            else newline();
            previous = &piece;
            continue;
        }
        if (type == TokenType::LeftBrace)
        {
            if (options.braceStyle == BraceStyle::Allman && !atLineStart) newline();
            else ensureSpace();
            append("{"); ++depth; newline(); previous = &piece; continue;
        }
        if (type == TokenType::Semicolon)
        {
            while (!output.empty() && output.back() == ' ') output.pop_back();
            append(";");
            if (parenDepth == 0) newline(); else ensureSpace();
            previous = &piece; continue;
        }
        if (type == TokenType::Comma)
        {
            while (!output.empty() && output.back() == ' ') output.pop_back();
            append(","); if (options.spaceAfterComma) ensureSpace();
            if (options.wrapLines && options.maxLineLength > 0)
            {
                const auto lineStart = output.find_last_of('\n');
                const auto lineLength = output.size() - (lineStart == std::string::npos ? 0 : lineStart + 1);
                if (lineLength > options.maxLineLength && parenDepth > 0) { newline(); ++depth; ensureIndent(); --depth; }
            }
            previous = &piece; continue;
        }
        if (type == TokenType::LeftParen)
        {
            if (previous && (previous->type == TokenType::If || previous->type == TokenType::While || previous->type == TokenType::For)) ensureSpace();
            else if (previous && previous->type == TokenType::Func) ensureSpace();
            append("("); ++parenDepth;
            if (options.spaceInsideParentheses && next && next->type != TokenType::RightParen) ensureSpace();
            previous = &piece; continue;
        }
        if (type == TokenType::RightParen)
        {
            while (!output.empty() && output.back() == ' ') output.pop_back();
            if (options.spaceInsideParentheses && previous && previous->type != TokenType::LeftParen) ensureSpace();
            append(")"); if (parenDepth) --parenDepth;
            previous = &piece; continue;
        }
        if (type == TokenType::LeftBracket)
        { append("["); ++bracketDepth; previous = &piece; continue; }
        if (type == TokenType::RightBracket)
        { while (!output.empty() && output.back() == ' ') output.pop_back(); append("]"); if (bracketDepth) --bracketDepth; previous = &piece; continue; }
        if (type == TokenType::Dot)
        { while (!output.empty() && output.back() == ' ') output.pop_back(); append("."); previous = &piece; continue; }

        const bool unary = (type == TokenType::Not || type == TokenType::Plus || type == TokenType::Minus) &&
            (!previous || previous->comment || previous->type == TokenType::LeftParen || previous->type == TokenType::Comma ||
             previous->type == TokenType::Assign || isOperator(previous->type) || previous->type == TokenType::Return);
        if (isOperator(type))
        {
            if (unary) { if (type == TokenType::Not) { /* ! is unary */ } else if (previous && wordLike(previous)) ensureSpace(); }
            else if (options.spaceAroundOperators) ensureSpace();
            append(piece.text);
            if (!unary && options.spaceAroundOperators) ensureSpace();
            previous = &piece; continue;
        }
        if (type == TokenType::Not)
        { if (previous && wordLike(previous)) ensureSpace(); append("!"); previous = &piece; continue; }

        if (previous && !previous->comment &&
            ((wordLike(previous) || previous->type == TokenType::RightParen || previous->type == TokenType::RightBracket) &&
             identifierLike(type))) ensureSpace();
        append(piece.text);
        previous = &piece;
    }
    while (!output.empty() && (output.back() == ' ' || output.back() == '\t' || output.back() == '\n')) output.pop_back();
    if (options.finalNewline && !output.empty()) output.push_back('\n');

    try
    {
        const auto formattedTokens = Lexer(output, filename).tokenize();
        std::vector<std::pair<TokenType, std::string>> before, after;
        for (const auto& token : tokens) if (token.type != TokenType::Eof && token.type != TokenType::DocumentationComment) before.emplace_back(token.type, token.value);
        for (const auto& token : formattedTokens) if (token.type != TokenType::Eof && token.type != TokenType::DocumentationComment) after.emplace_back(token.type, token.value);
        if (before != after)
        { result.errors.push_back("Formatting changed the token sequence; source was left unchanged."); result.text = source; return result; }
    }
    catch (const LexerError& error)
    { result.errors.push_back(std::string("Formatted output is not lexically valid: ") + error.what()); result.text = source; return result; }
    if (options.sortImports) output = sortDirectiveLines(output);
    result.text = std::move(output);
    return result;
}

FormatterOptions Formatter::loadOptions(const std::string& json, FormatterOptions options)
{
    const auto first = json.find_first_not_of(" \t\r\n");
    const auto last = json.find_last_not_of(" \t\r\n");
    if (first == std::string::npos || json[first] != '{' || json[last] != '}')
        throw std::invalid_argument("Formatter configuration must be a JSON object.");
    const auto stringOption = [&](const std::string& name) -> std::string
    {
        std::smatch match;
        const std::regex expression("\\\"" + name + "\\\"\\s*:\\s*\\\"([^\\\"]+)\\\"");
        return std::regex_search(json, match, expression) ? match[1].str() : std::string{};
    };
    const auto boolOption = [&](const std::string& name, const bool fallback)
    {
        std::smatch match;
        const std::regex expression("\\\"" + name + "\\\"\\s*:\\s*(true|false)");
        if (!std::regex_search(json, match, expression)) return fallback;
        return match[1].str() == "true";
    };
    const auto numberOption = [&](const std::string& name, const std::size_t fallback)
    {
        std::smatch match;
        const std::regex expression("\\\"" + name + "\\\"\\s*:\\s*([0-9]+)");
        if (!std::regex_search(json, match, expression)) return fallback;
        try { return static_cast<std::size_t>(std::stoul(match[1].str())); } catch (...) { return fallback; }
    };
    const auto indentStyle = stringOption("indentStyle");
    if (indentStyle == "tabs") options.indentStyle = IndentStyle::Tabs;
    else if (indentStyle == "spaces") options.indentStyle = IndentStyle::Spaces;
    else if (!indentStyle.empty()) throw std::invalid_argument("indentStyle must be 'spaces' or 'tabs'.");
    const auto braceStyle = stringOption("braceStyle");
    if (braceStyle == "K&R" || braceStyle == "k&r" || braceStyle == "kr") options.braceStyle = BraceStyle::KAndR;
    else if (braceStyle == "Allman" || braceStyle == "allman") options.braceStyle = BraceStyle::Allman;
    else if (!braceStyle.empty()) throw std::invalid_argument("braceStyle must be 'Allman' or 'K&R'.");
    options.indentWidth = numberOption("indentWidth", options.indentWidth);
    options.maxLineLength = numberOption("maxLineLength", options.maxLineLength);
    options.wrapLines = boolOption("wrapLines", options.wrapLines);
    options.spaceAroundOperators = boolOption("spaceAroundOperators", options.spaceAroundOperators);
    options.spaceAfterComma = boolOption("spaceAfterComma", options.spaceAfterComma);
    options.spaceInsideParentheses = boolOption("spaceInsideParentheses", options.spaceInsideParentheses);
    options.blankLineBetweenDeclarations = boolOption("blankLineBetweenDeclarations", options.blankLineBetweenDeclarations);
    options.finalNewline = boolOption("finalNewline", options.finalNewline);
    options.sortImports = boolOption("sortImports", options.sortImports);
    return options;
}
} // namespace wobble
