#pragma once

#include "AST.hpp"
#include "../Lexer/Token.hpp"

#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

namespace wobble
{
class ParserError final : public std::runtime_error
{
public:
    ParserError(std::string description, SourceLocation location);

    [[nodiscard]] const std::string& description() const noexcept { return description_; }
    [[nodiscard]] const SourceLocation& location() const noexcept { return location_; }

private:
    static std::string formatMessage(const std::string& description,
                                    const SourceLocation& location);

    std::string description_;
    SourceLocation location_;
};

struct ParseResult
{
    std::unique_ptr<Program> program;
    std::vector<ParserError> errors;

    [[nodiscard]] bool successful() const noexcept { return errors.empty(); }
};

class Parser final
{
public:
    explicit Parser(std::vector<Token> tokens);
    [[nodiscard]] ParseResult parse();

private:
    [[nodiscard]] const Token& current() const;
    [[nodiscard]] const Token& previous() const;
    [[nodiscard]] const Token& advance();
    [[nodiscard]] bool atEnd() const;
    [[nodiscard]] bool check(TokenType type) const;
    bool match(TokenType type);
    const Token& consume(TokenType type, const std::string& message);
    [[nodiscard]] SourceLocation locationOf(const Token& token) const;
    [[nodiscard]] ParserError error(const Token& token, const std::string& message) const;
    [[nodiscard]] bool isTypeToken(TokenType type, bool allowVoid = false) const noexcept;
    [[nodiscard]] bool isTypedDeclarationStart() const noexcept;
    [[nodiscard]] bool isDeclarationStart() const noexcept;
    [[nodiscard]] bool isStatementStart() const noexcept;
    void synchronize(bool stopAtRightBrace);

    [[nodiscard]] std::unique_ptr<Declaration> parseDeclaration(
        AccessModifier access = AccessModifier::Default);
    [[nodiscard]] std::string takeDocumentation();
    [[nodiscard]] std::unique_ptr<UsingDeclaration> parseUsing();
    [[nodiscard]] std::unique_ptr<ImportDeclaration> parseImport();
    [[nodiscard]] std::unique_ptr<NamespaceDeclaration> parseNamespace();
    [[nodiscard]] std::unique_ptr<ClassDeclaration> parseClass(AccessModifier access = AccessModifier::Default);
    [[nodiscard]] std::unique_ptr<Declaration> parseTypedDeclaration(
        AccessModifier access, bool allowVoid, bool isConstant = false);
    [[nodiscard]] std::unique_ptr<FunctionDeclaration> parseFunction(
        std::string returnType, const Token& name, AccessModifier access);
    [[nodiscard]] std::unique_ptr<VariableDeclaration> parseVariable(
        std::string type, const Token& name, bool isConstant, AccessModifier access,
        bool consumeSemicolon = true);
    [[nodiscard]] std::string parseType(bool allowVoid = false);
    [[nodiscard]] std::vector<Parameter> parseParameters();

    [[nodiscard]] std::unique_ptr<Statement> parseStatement();
    [[nodiscard]] std::unique_ptr<BlockStatement> parseBlock();
    [[nodiscard]] std::unique_ptr<Statement> parseIfStatement();
    [[nodiscard]] std::unique_ptr<Statement> parseWhileStatement();
    [[nodiscard]] std::unique_ptr<Statement> parseForStatement();
    [[nodiscard]] std::unique_ptr<Statement> parseReturnStatement();
    [[nodiscard]] std::unique_ptr<Statement> parseDeleteStatement();
    [[nodiscard]] std::unique_ptr<Statement> parseWmOnQuitStatement();
    [[nodiscard]] std::unique_ptr<Expression> parseArrayInitializer();
    void consumeSemicolon(const std::string& description);

    [[nodiscard]] std::unique_ptr<Expression> parseExpression();
    [[nodiscard]] std::unique_ptr<Expression> parseAssignment();
    [[nodiscard]] std::unique_ptr<Expression> parseLogicalOr();
    [[nodiscard]] std::unique_ptr<Expression> parseLogicalAnd();
    [[nodiscard]] std::unique_ptr<Expression> parseEquality();
    [[nodiscard]] std::unique_ptr<Expression> parseComparison();
    [[nodiscard]] std::unique_ptr<Expression> parseTerm();
    [[nodiscard]] std::unique_ptr<Expression> parseFactor();
    [[nodiscard]] std::unique_ptr<Expression> parseUnary();
    [[nodiscard]] std::unique_ptr<Expression> parsePostfix();
    [[nodiscard]] std::unique_ptr<Expression> parsePrimary();
    [[nodiscard]] std::vector<std::unique_ptr<Expression>> parseArguments();
    [[nodiscard]] std::unique_ptr<Expression> makeBinary(
        std::unique_ptr<Expression> left, const Token& op,
        std::unique_ptr<Expression> right);

    std::vector<Token> tokens_;
    std::size_t currentIndex_ = 0;
    std::vector<ParserError> errors_;
};
} // namespace wobble
