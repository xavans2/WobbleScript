#pragma once

#include "Token.hpp"

#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

namespace wobble
{
class LexerError final : public std::runtime_error
{
public:
    LexerError(std::string description, std::string filename,
               std::size_t line, std::size_t column);

    [[nodiscard]] const std::string& description() const noexcept { return description_; }
    [[nodiscard]] const std::string& filename() const noexcept { return filename_; }
    [[nodiscard]] std::size_t line() const noexcept { return line_; }
    [[nodiscard]] std::size_t column() const noexcept { return column_; }

private:
    static std::string formatMessage(const std::string& description,
                                    const std::string& filename,
                                    std::size_t line, std::size_t column);

    std::string description_;
    std::string filename_;
    std::size_t line_;
    std::size_t column_;
};

class Lexer final
{
public:
    Lexer(std::string source, std::string filename);

    [[nodiscard]] std::vector<Token> tokenize();

private:
    [[nodiscard]] bool atEnd() const noexcept;
    [[nodiscard]] char peek(std::size_t offset = 0) const noexcept;
    char advance();
    void skipWhitespaceAndComments();
    void scanToken(std::vector<Token>& tokens);
    void scanNumber(std::vector<Token>& tokens, std::size_t line, std::size_t column);
    void scanIdentifier(std::vector<Token>& tokens, std::size_t line, std::size_t column);
    void scanString(std::vector<Token>& tokens, std::size_t line, std::size_t column);
    void scanCharacter(std::vector<Token>& tokens, std::size_t line, std::size_t column);
    [[nodiscard]] char decodeEscape(std::size_t line, std::size_t column);
    void addToken(std::vector<Token>& tokens, TokenType type,
                  std::string value, std::size_t line, std::size_t column) const;
    [[noreturn]] void fail(const std::string& description,
                           std::size_t line, std::size_t column) const;

    std::string source_;
    std::string filename_;
    std::size_t current_ = 0;
    std::size_t line_ = 1;
    std::size_t column_ = 1;
    bool previousWasCarriageReturn_ = false;
};
} // namespace wobble
