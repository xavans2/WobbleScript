#pragma once

#include "Scope.hpp"
#include "SemanticError.hpp"
#include "TypeSystem.hpp"
#include "../Diagnostics/Diagnostic.hpp"
#include "../Parser/AST.hpp"

#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace wobble
{
struct SemanticResult
{
    SemanticResult() = default;
    SemanticResult(std::vector<SemanticError> diagnostics,std::vector<Diagnostic> warningList = {})
        :errors(std::move(diagnostics)),warnings(std::move(warningList)){}

    std::vector<SemanticError> errors;
    std::vector<Diagnostic> warnings;

    [[nodiscard]] bool successful() const noexcept { return errors.empty(); }
};

class SemanticAnalyzer final
{
public:
    [[nodiscard]] SemanticResult analyze(const Program& program);

private:
    struct ExpressionInfo
    {
        std::string type = "<unknown>";
        Symbol* symbol = nullptr;
        Scope* namespaceScope = nullptr;
        bool isLValue = false;
    };

    void reset();
    void registerBuiltins();
    void registerMmBuiltins();
    void registerMathBuiltins();
    void registerInputBuiltins();
    void registerWmBuiltins();
    void registerDeclarations(const std::vector<std::unique_ptr<Declaration>>& declarations,
                             Scope& scope);
    void registerDeclaration(const Declaration& declaration, Scope& scope);
    void registerNamespace(const NamespaceDeclaration& declaration, Scope& parentScope);
    void registerClass(const ClassDeclaration& declaration, Scope& parentScope);
    void registerVariable(const VariableDeclaration& declaration, Scope& scope, bool isField);
    void registerFunction(const FunctionDeclaration& declaration, Scope& scope, bool isMethod);
    [[nodiscard]] Scope* getNamespaceScope(const std::string& dottedName, Scope& parentScope,
                                           const SourceLocation& location);

    void analyzeDeclarations(const std::vector<std::unique_ptr<Declaration>>& declarations,
                             Scope& scope);
    void analyzeDeclaration(const Declaration& declaration);
    void analyzeUsing(const UsingDeclaration& declaration);
    void processImports(const std::vector<std::unique_ptr<Declaration>>& declarations);
    [[nodiscard]] Scope* findNamespace(const std::string& qualifiedName) const;
    void reportIfInaccessible(const Symbol* symbol,const SourceLocation& useLocation);
    void analyzeNamespace(const NamespaceDeclaration& declaration);
    void analyzeClass(const ClassDeclaration& declaration);
    void analyzeFunction(const FunctionDeclaration& declaration);
    void analyzeVariable(const VariableDeclaration& declaration);
    [[nodiscard]] bool analyzeBlock(const BlockStatement& block, Scope& parentScope);
    [[nodiscard]] bool analyzeStatement(const Statement& statement);

    [[nodiscard]] ExpressionInfo analyzeExpression(const Expression& expression);
    [[nodiscard]] ExpressionInfo analyzeAssignment(const AssignmentExpression& expression);
    [[nodiscard]] ExpressionInfo analyzeBinary(const BinaryExpression& expression);
    [[nodiscard]] ExpressionInfo analyzeUnary(const UnaryExpression& expression);
    [[nodiscard]] ExpressionInfo analyzeIdentifier(const IdentifierExpression& expression);
    [[nodiscard]] ExpressionInfo analyzeMemberAccess(const MemberAccessExpression& expression);
    [[nodiscard]] ExpressionInfo analyzeArrayAccess(const ArrayAccessExpression& expression);
    [[nodiscard]] ExpressionInfo analyzeCall(const FunctionCallExpression& expression);
    [[nodiscard]] ExpressionInfo analyzeNew(const NewExpression& expression);
    [[nodiscard]] ExpressionInfo analyzeArrayInitializer(
        const ArrayInitializerExpression& expression);

    [[nodiscard]] Symbol* defineLocalValue(Symbol symbol);
    [[nodiscard]] Symbol* lookupClassSymbol(const std::string& type) const;
    [[nodiscard]] bool isValidType(const std::string& type, bool allowVoid,
                                   const SourceLocation& location);
    [[nodiscard]] bool isCallable(const Symbol* symbol) const noexcept;
    [[nodiscard]] bool isValueSymbol(const Symbol* symbol) const noexcept;
    [[nodiscard]] ExpressionInfo expressionInfo(Symbol* symbol) const;
    void checkInitializer(const VariableDeclaration& declaration, const std::string& type);
    void checkCallArguments(const Symbol& function,
                            const std::vector<std::unique_ptr<Expression>>& arguments,
                            const SourceLocation& location);
    void checkCondition(const Expression& expression, const std::string& context);
    void report(const std::string& code, const std::string& description,
                const SourceLocation& location);
    void reportWarning(const std::string& code, const std::string& description,
                       const SourceLocation& location);
    bool containsMmImport(const std::vector<std::unique_ptr<Declaration>>& declarations) const;
    bool containsInputManagerImport(const std::vector<std::unique_ptr<Declaration>>& declarations) const;

    std::unique_ptr<Scope> globalScope_;
    Scope* currentScope_ = nullptr;
    Scope* currentClassScope_ = nullptr;
    Symbol* currentFunction_ = nullptr;
    std::size_t loopDepth_ = 0;
    std::vector<SemanticError> errors_;
    std::vector<Diagnostic> warnings_;
    std::unordered_set<std::string> reportedErrors_;
    std::unordered_map<const NamespaceDeclaration*, Scope*> namespaceScopes_;
    std::unordered_map<const ClassDeclaration*, Scope*> classScopes_;
    std::unordered_map<const FunctionDeclaration*, Symbol*> functionSymbols_;
    std::unordered_map<const VariableDeclaration*, Symbol*> variableSymbols_;
    bool mmImported_ = false;
    bool inputManagerImported_ = false;
    bool wmImported_ = false;
    std::string currentSourceFile_;
};
} // namespace wobble
