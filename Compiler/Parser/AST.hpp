#pragma once

#include "../Lexer/TokenType.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wobble
{
struct SourceLocation
{
    std::string filename;
    std::size_t line = 1;
    std::size_t column = 1;
};

struct Node
{
    explicit Node(SourceLocation sourceLocation) : location(std::move(sourceLocation)) {}
    virtual ~Node() = default;
    SourceLocation location;
    std::string documentation;
};

struct Expression : Node
{
    using Node::Node;
};

struct Statement : Node
{
    using Node::Node;
};

struct Declaration : Statement
{
    using Statement::Statement;
};

struct ModuleDeclaration final : Node
{
    using Node::Node;
    std::string name;
    std::string filePath;
    std::string nameSpace;
    std::vector<std::string> dependencies;
};

struct Program final : Node
{
    using Node::Node;
    std::vector<std::unique_ptr<Declaration>> declarations;
    std::vector<std::unique_ptr<ModuleDeclaration>> modules;
};

enum class AccessModifier
{
    Default,
    Public,
    Private
};

[[nodiscard]] const char* accessModifierName(AccessModifier access) noexcept;

struct NamespaceDeclaration final : Declaration
{
    using Declaration::Declaration;
    std::string name;
    std::vector<std::unique_ptr<Declaration>> declarations;
};

struct UsingDeclaration final : Declaration
{
    using Declaration::Declaration;
    std::string name;
};

struct ImportAlias final
{
    std::string name;
};

enum class ImportTargetKind { Unresolved, Module, Namespace, Symbol, Builtin };

struct ImportDeclaration final : Declaration
{
    using Declaration::Declaration;
    std::string path;
    std::optional<ImportAlias> alias;
    ImportTargetKind targetKind = ImportTargetKind::Unresolved;
    std::string resolvedModule;
    std::string resolvedNamespace;
    std::string resolvedSymbol;
    std::string resolvedFile;
};

struct NamespaceImport final : Node
{
    using Node::Node;
    std::string path;
    std::optional<ImportAlias> alias;
};

struct SymbolImport final : Node
{
    using Node::Node;
    std::string module;
    std::string symbol;
    std::optional<ImportAlias> alias;
};

struct Parameter
{
    SourceLocation location;
    std::string type;
    std::string name;
};

struct VariableDeclaration final : Declaration
{
    using Declaration::Declaration;
    std::string type;
    std::string name;
    std::unique_ptr<Expression> initializer;
    bool isConstant = false;
    AccessModifier access = AccessModifier::Default;
};

struct BlockStatement;

struct FunctionDeclaration final : Declaration
{
    using Declaration::Declaration;
    std::string returnType;
    std::string name;
    std::vector<Parameter> parameters;
    std::unique_ptr<BlockStatement> body;
    AccessModifier access = AccessModifier::Default;
};

struct ClassDeclaration final : Declaration
{
    using Declaration::Declaration;
    std::string name;
    AccessModifier access = AccessModifier::Default;
    std::vector<std::unique_ptr<VariableDeclaration>> fields;
    std::vector<std::unique_ptr<FunctionDeclaration>> methods;
};

struct BlockStatement final : Statement
{
    using Statement::Statement;
    std::vector<std::unique_ptr<Statement>> statements;
};

struct ExpressionStatement final : Statement
{
    using Statement::Statement;
    std::unique_ptr<Expression> expression;
};

struct IfStatement final : Statement
{
    using Statement::Statement;
    std::unique_ptr<Expression> condition;
    std::unique_ptr<Statement> thenBranch;
    std::unique_ptr<Statement> elseBranch;
};

struct WhileStatement final : Statement
{
    using Statement::Statement;
    std::unique_ptr<Expression> condition;
    std::unique_ptr<Statement> body;
};

struct ForStatement final : Statement
{
    using Statement::Statement;
    std::unique_ptr<Statement> initializer;
    std::unique_ptr<Expression> condition;
    std::unique_ptr<Expression> increment;
    std::unique_ptr<Statement> body;
};

struct ReturnStatement final : Statement
{
    using Statement::Statement;
    std::unique_ptr<Expression> value;
};

struct DeleteStatement final : Statement
{
    using Statement::Statement;
    std::unique_ptr<Expression> target;
};

struct WmOnQuitStatement final : Statement
{
    using Statement::Statement;
    std::unique_ptr<BlockStatement> body;
};

struct BreakStatement final : Statement
{
    using Statement::Statement;
};

struct ContinueStatement final : Statement
{
    using Statement::Statement;
};

struct AssignmentExpression final : Expression
{
    using Expression::Expression;
    std::unique_ptr<Expression> target;
    std::string op;
    std::unique_ptr<Expression> value;
};

struct BinaryExpression final : Expression
{
    using Expression::Expression;
    std::unique_ptr<Expression> left;
    std::string op;
    std::unique_ptr<Expression> right;
};

struct UnaryExpression final : Expression
{
    using Expression::Expression;
    std::string op;
    std::unique_ptr<Expression> operand;
    bool isPostfix = false;
};

struct LiteralExpression final : Expression
{
    using Expression::Expression;
    TokenType literalType = TokenType::Integer;
    std::string value;
};

struct IdentifierExpression final : Expression
{
    using Expression::Expression;
    std::string name;
};

struct FunctionCallExpression final : Expression
{
    using Expression::Expression;
    std::unique_ptr<Expression> callee;
    std::vector<std::unique_ptr<Expression>> arguments;
    std::string genericArgument;
};

struct MemberAccessExpression final : Expression
{
    using Expression::Expression;
    std::unique_ptr<Expression> object;
    std::string member;
    bool throughPointer = false;
};

struct ArrayAccessExpression final : Expression
{
    using Expression::Expression;
    std::unique_ptr<Expression> array;
    std::unique_ptr<Expression> index;
};

struct NewExpression final : Expression
{
    using Expression::Expression;
    std::string typeName;
    std::vector<std::unique_ptr<Expression>> arguments;
    bool pointerAllocation = false;
    std::unique_ptr<Expression> arraySize;
};

struct ArrayInitializerExpression final : Expression
{
    using Expression::Expression;
    std::vector<std::unique_ptr<Expression>> elements;
};

[[nodiscard]] std::string printAst(const Program& program);
} // namespace wobble
