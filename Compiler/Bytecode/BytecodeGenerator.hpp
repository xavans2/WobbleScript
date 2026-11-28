#pragma once

#include "Bytecode.hpp"
#include "../Semantic/SemanticAnalyzer.hpp"

#include <string>
#include <unordered_map>
#include <vector>

namespace wobble
{
class BytecodeGenerator final
{
public:
    [[nodiscard]] Bytecode generate(const Program& program, const SemanticResult& semantic,
                                    std::string sourceFile = {}, bool includeDebugInfo = true);

private:
    struct FunctionWork { const FunctionDeclaration* ast; std::uint32_t id; std::string ns;
                          std::uint32_t classId = NoFunction; bool initializer = false;
                          const BlockStatement* callbackBody = nullptr; };
    struct ClassWork { const ClassDeclaration* ast; std::uint32_t id; std::string ns;
                       std::uint32_t initializer = NoFunction; };
    struct Slot { std::uint32_t index; std::string type; bool global = false; bool field = false;
                  std::uint32_t classId = NoFunction; };
    struct Loop { std::size_t continueTarget = 0; std::vector<std::size_t> breaks;
                  std::vector<std::size_t> continues; };

    std::uint32_t intern(const std::string& value);
    std::uint32_t constant(ConstantKind kind, ConstantValue value);
    std::size_t emit(Opcode op, const SourceLocation& loc, std::vector<std::int64_t> args = {});
    void patch(std::size_t instruction, std::size_t target);
    void collect(const std::vector<std::unique_ptr<Declaration>>& declarations,
                 const std::string& ns);
    void emitDeclarations(const std::vector<std::unique_ptr<Declaration>>& declarations,
                          const std::string& ns);
    void emitFunction(const FunctionWork& work);
    void pushScope();
    void popScope();
    void recordDebugVariable(const std::string& name, const std::string& type,
                             std::uint32_t slot, const SourceLocation& location,
                             bool isParameter = false, bool isReceiver = false);
    void emitStatement(const Statement& statement);
    std::string emitExpression(const Expression& expression);
    std::string emitExpressionAs(const Expression& expression,const std::string& expectedType);
    std::string emitPointerAllocation(const NewExpression& expression);
    void convert(const std::string& from, const std::string& to, const SourceLocation& loc);
    std::string typeOf(const Expression& expression) const;
    void emitCall(const FunctionCallExpression& call);
    void emitVariable(const VariableDeclaration& variable);
    void emitDefault(const std::string& type, const SourceLocation& loc);
    Slot resolve(const std::string& name, const SourceLocation& loc) const;
    const FunctionWork* resolveFunction(const Expression& callee) const;
    const ClassWork* resolveClass(const std::string& type) const;
    const FunctionMetadata& function(std::uint32_t id) const;
    std::uint32_t temp(const SourceLocation& loc);
    std::string qualify(const std::string& ns, const std::string& name) const;

    Bytecode code_;
    std::string sourceFile_;
    std::unordered_map<std::string,std::uint32_t> strings_;
    std::unordered_map<std::string,std::uint32_t> functionIds_;
    std::unordered_map<std::string,std::string> namespaceAliases_;
    std::vector<FunctionWork> functions_;
    std::unordered_map<const WmOnQuitStatement*,std::uint32_t> quitHandlerIds_;
    std::unordered_map<std::string,std::uint32_t> classIds_;
    std::vector<ClassWork> classes_;
    std::unordered_map<std::string,Slot> globals_;
    std::unordered_map<std::string,std::uint32_t> fields_;
    std::vector<std::unordered_map<std::string,Slot>> scopes_;
    std::vector<std::vector<std::size_t>> debugScopes_;
    std::uint32_t nextDebugScopeId_ = 0;
    std::vector<Loop> loops_;
    std::string currentNamespace_;
    std::uint32_t currentClass_ = NoFunction;
    std::uint32_t currentFunction_ = NoFunction;
    std::uint32_t nextLocal_ = 0;
    bool inputManagerEnabled_ = false;
    bool wmEnabled_ = false;
    bool includeDebugInfo_ = true;
};
} // namespace wobble
