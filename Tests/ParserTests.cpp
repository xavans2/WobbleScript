#include "AST.hpp"
#include "Lexer.hpp"
#include "Parser.hpp"

#include <iostream>
#include <string>
#include <utility>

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

wobble::ParseResult parse(const std::string& source, const std::string& filename = "Test.wbs")
{
    wobble::Lexer lexer(source, filename);
    wobble::Parser parser(lexer.tokenize());
    return parser.parse();
}

template <typename NodeType>
const NodeType* as(const wobble::Node* node)
{
    return dynamic_cast<const NodeType*>(node);
}

void testEmptyAndDeclarations()
{
    const auto empty = parse("");
    expect(empty.successful() && empty.program->declarations.empty(), "empty program");

    const auto result = parse("namespace Main { class Player { public int health = 100; "
                              "private void Damage(int amount) { health -= amount; } } }");
    expect(result.successful(), "namespace, class, fields, methods parse cleanly");
    expect(result.program->declarations.size() == 1, "program contains namespace");
    if (result.program->declarations.size() == 1)
    {
        const auto* nameSpace = as<wobble::NamespaceDeclaration>(result.program->declarations[0].get());
        expect(nameSpace != nullptr && nameSpace->name == "Main", "namespace name is retained");
        if (nameSpace != nullptr)
        {
            expect(nameSpace->declarations.size() == 1, "namespace contains class");
            const auto* classNode = as<wobble::ClassDeclaration>(nameSpace->declarations[0].get());
            expect(classNode != nullptr && classNode->name == "Player", "class name is retained");
            if (classNode != nullptr)
            {
                expect(classNode->fields.size() == 1 && classNode->methods.size() == 1,
                       "class stores fields and methods separately");
                if (!classNode->fields.empty())
                {
                    expect(classNode->fields[0]->type == "int" &&
                           classNode->fields[0]->name == "health" &&
                           classNode->fields[0]->access == wobble::AccessModifier::Public,
                           "field type, name and access modifier");
                }
                const auto defaults = parse("class Defaults { int value; }");
                const auto* defaultClass = defaults.program->declarations.empty() ? nullptr :
                    as<wobble::ClassDeclaration>(defaults.program->declarations[0].get());
                expect(defaultClass != nullptr && !defaultClass->fields.empty() &&
                       defaultClass->fields[0]->access == wobble::AccessModifier::Private,
                       "class fields default to private access");
                if (!classNode->methods.empty())
                {
                    const auto& method = *classNode->methods[0];
                    expect(method.returnType == "void" && method.name == "Damage" &&
                           method.access == wobble::AccessModifier::Private,
                           "method signature and access modifier");
                    expect(method.parameters.size() == 1 &&
                           method.parameters[0].type == "int" &&
                           method.parameters[0].name == "amount",
                           "function parameter is represented");
                }
            }
        }
    }
}

void testVariablesFunctionsAndLocations()
{
    const auto result = parse("const int maxHealth = 100;\nint Add(int a, int b) { return a + b; }",
                              "Main.wbs");
    expect(result.successful() && result.program->declarations.size() == 2,
           "top-level variables and functions");
    if (result.program->declarations.size() == 2)
    {
        const auto* variable = as<wobble::VariableDeclaration>(result.program->declarations[0].get());
        expect(variable != nullptr && variable->isConstant && variable->type == "int" &&
               variable->name == "maxHealth" && variable->initializer != nullptr,
               "constant variable initializer");
        const auto* function = as<wobble::FunctionDeclaration>(result.program->declarations[1].get());
        expect(function != nullptr && function->returnType == "int" &&
               function->name == "Add" && function->parameters.size() == 2,
               "function return type, name and parameters");
        if (function != nullptr)
        {
            expect(function->location.filename == "Main.wbs" && function->location.line == 2,
                   "AST source location is retained");
            expect(function->body != nullptr && function->body->statements.size() == 1 &&
                   as<wobble::ReturnStatement>(function->body->statements[0].get()) != nullptr,
                   "function body contains return statement");
        }
    }
}

void testStatementsAndLoops()
{
    const auto result = parse(
        "void Run() { if (true) { break; } else if (false) { continue; } else { return; } "
        "while (ready) { return 1; } for (int i = 0; i < 10; i++) { print(i); } }");
    expect(result.successful(), "if/else, while, for and control statements parse");
    const auto* function = result.program->declarations.empty() ? nullptr :
        as<wobble::FunctionDeclaration>(result.program->declarations[0].get());
    expect(function != nullptr && function->body->statements.size() == 3,
           "function body has if, while and for");
    if (function != nullptr && function->body->statements.size() == 3)
    {
        const auto* ifStatement = as<wobble::IfStatement>(function->body->statements[0].get());
        expect(ifStatement != nullptr && ifStatement->elseBranch != nullptr &&
               as<wobble::IfStatement>(ifStatement->elseBranch.get()) != nullptr,
               "else-if is represented as a nested if statement");
        if (ifStatement != nullptr)
        {
            const auto* thenBlock = as<wobble::BlockStatement>(ifStatement->thenBranch.get());
            const auto* elseIf = as<wobble::IfStatement>(ifStatement->elseBranch.get());
            expect(thenBlock != nullptr && !thenBlock->statements.empty() &&
                   as<wobble::BreakStatement>(thenBlock->statements[0].get()) != nullptr,
                   "break is represented in the then block");
            expect(elseIf != nullptr && elseIf->thenBranch != nullptr &&
                   as<wobble::BlockStatement>(elseIf->thenBranch.get()) != nullptr,
                   "else-if body is represented");
            if (elseIf != nullptr)
            {
                const auto* elseIfBlock = as<wobble::BlockStatement>(elseIf->thenBranch.get());
                expect(elseIfBlock != nullptr && !elseIfBlock->statements.empty() &&
                       as<wobble::ContinueStatement>(elseIfBlock->statements[0].get()) != nullptr,
                       "continue is represented in the else-if block");
                const auto* finalBlock = as<wobble::BlockStatement>(elseIf->elseBranch.get());
                expect(finalBlock != nullptr && !finalBlock->statements.empty() &&
                       as<wobble::ReturnStatement>(finalBlock->statements[0].get()) != nullptr,
                       "return is represented in the final else block");
            }
        }
        const auto* whileStatement = as<wobble::WhileStatement>(function->body->statements[1].get());
        expect(whileStatement != nullptr, "while statement node");
        const auto* forStatement = as<wobble::ForStatement>(function->body->statements[2].get());
        expect(forStatement != nullptr && forStatement->initializer != nullptr &&
               forStatement->condition != nullptr && forStatement->increment != nullptr,
               "for initializer, condition and increment");
        if (forStatement != nullptr)
        {
            const auto* increment = as<wobble::UnaryExpression>(forStatement->increment.get());
            expect(increment != nullptr && increment->op == "++" && increment->isPostfix,
                   "for increment is a postfix unary expression");
        }
    }
}

void testExpressionPrecedenceAndAssignment()
{
    const auto result = parse("void Test() { int result = 2 + 3 * 4; "
                              "int grouped = (2 + 3) * 4; value = 1 + 2; value *= 3; }");
    expect(result.successful() && result.program->declarations.size() == 1,
           "function with declarations and expressions");
    const auto* function = result.program->declarations.empty() ? nullptr :
        as<wobble::FunctionDeclaration>(result.program->declarations[0].get());
    expect(function != nullptr && function->body->statements.size() == 4,
           "body contains two declarations and two expression statements");
    if (function != nullptr && function->body->statements.size() >= 2)
    {
        const auto* resultVariable = as<wobble::VariableDeclaration>(function->body->statements[0].get());
        const auto* addition = resultVariable == nullptr ? nullptr :
            as<wobble::BinaryExpression>(resultVariable->initializer.get());
        expect(addition != nullptr && addition->op == "+", "addition is expression root");
        if (addition != nullptr)
        {
            const auto* multiplication = as<wobble::BinaryExpression>(addition->right.get());
            expect(multiplication != nullptr && multiplication->op == "*",
                   "multiplication binds tighter than addition");
        }
        const auto* groupedVariable = as<wobble::VariableDeclaration>(function->body->statements[1].get());
        const auto* multiplication = groupedVariable == nullptr ? nullptr :
            as<wobble::BinaryExpression>(groupedVariable->initializer.get());
        expect(multiplication != nullptr && multiplication->op == "*" &&
               as<wobble::BinaryExpression>(multiplication->left.get()) != nullptr,
               "parenthesized addition binds before multiplication");
        const auto* assignmentStatement = as<wobble::ExpressionStatement>(function->body->statements[2].get());
        const auto* assignment = assignmentStatement == nullptr ? nullptr :
            as<wobble::AssignmentExpression>(assignmentStatement->expression.get());
        expect(assignment != nullptr && assignment->op == "=", "assignment has a dedicated AST node");
        const auto* compoundStatement = as<wobble::ExpressionStatement>(function->body->statements[3].get());
        const auto* compound = compoundStatement == nullptr ? nullptr :
            as<wobble::AssignmentExpression>(compoundStatement->expression.get());
        expect(compound != nullptr && compound->op == "*=", "compound assignment operator is retained");
    }
}

void testUnaryCallsAndMembers()
{
    const auto result = parse("void Test() { !ready; -value; ++counter; counter--; "
                              "print(Add(10, 20)); player.position.x; "
                              "player.Damage(10); Mm.Collect(); }");
    expect(result.successful() && result.program->declarations.size() == 1,
           "unary, calls and member expressions parse");
    const auto* function = result.program->declarations.empty() ? nullptr :
        as<wobble::FunctionDeclaration>(result.program->declarations[0].get());
    expect(function != nullptr && function->body->statements.size() == 8,
           "unary, call and member statements are present");
    if (function != nullptr && function->body->statements.size() == 8)
    {
        const auto getExpression = [function](const std::size_t index) -> const wobble::Expression*
        {
            const auto* statement = as<wobble::ExpressionStatement>(function->body->statements[index].get());
            return statement == nullptr ? nullptr : statement->expression.get();
        };
        const auto* unary = as<wobble::UnaryExpression>(getExpression(0));
        expect(unary != nullptr && unary->op == "!", "prefix unary expression node");
        const auto* nestedCall = as<wobble::FunctionCallExpression>(getExpression(4));
        const auto* nestedArgumentCall = nestedCall == nullptr || nestedCall->arguments.empty() ? nullptr :
            as<wobble::FunctionCallExpression>(nestedCall->arguments[0].get());
        expect(nestedArgumentCall != nullptr && nestedArgumentCall->arguments.size() == 2,
               "nested function calls and argument lists");
        const auto* memberChain = as<wobble::MemberAccessExpression>(getExpression(5));
        expect(memberChain != nullptr &&
               as<wobble::MemberAccessExpression>(memberChain->object.get()) != nullptr,
               "chained member access is represented recursively");
        const auto* methodCall = as<wobble::FunctionCallExpression>(getExpression(6));
        expect(methodCall != nullptr &&
               as<wobble::MemberAccessExpression>(methodCall->callee.get()) != nullptr,
               "member method call retains member access as callee");
    }
}

void testArraysAndObjectCreation()
{
    const auto result = parse("void Test() { int[] numbers = { 10, 20, 30 }; "
                              "numbers[1] = 50; Player player = new Player(100, \"Xavis\"); }");
    const auto* function = result.program->declarations.empty() ? nullptr :
        as<wobble::FunctionDeclaration>(result.program->declarations[0].get());
    expect(result.successful() && function != nullptr && function->body->statements.size() == 3,
           "array and object creation syntax");
    if (function != nullptr && function->body->statements.size() == 3)
    {
        const auto* array = as<wobble::VariableDeclaration>(function->body->statements[0].get());
        expect(array != nullptr && array->type == "int[]", "array type syntax");
        const auto* initializer = array == nullptr ? nullptr :
            as<wobble::ArrayInitializerExpression>(array->initializer.get());
        expect(initializer != nullptr && initializer->elements.size() == 3,
               "array initializer elements");

        const auto* assignmentStatement = as<wobble::ExpressionStatement>(function->body->statements[1].get());
        const auto* assignment = assignmentStatement == nullptr ? nullptr :
            as<wobble::AssignmentExpression>(assignmentStatement->expression.get());
        expect(assignment != nullptr &&
               as<wobble::ArrayAccessExpression>(assignment->target.get()) != nullptr,
               "array indexing assignment target");

        const auto* object = as<wobble::VariableDeclaration>(function->body->statements[2].get());
        const auto* creation = object == nullptr ? nullptr :
            as<wobble::NewExpression>(object->initializer.get());
        expect(creation != nullptr && creation->typeName == "Player" &&
               creation->arguments.size() == 2, "constructor call and arguments");
    }
}

void testErrorsAndRecovery()
{
    const auto missingSemicolon = parse("int value = 10", "Missing.wbs");
    expect(!missingSemicolon.successful() && !missingSemicolon.errors.empty(),
           "missing semicolon is reported");
    if (!missingSemicolon.errors.empty())
    {
        expect(missingSemicolon.errors[0].location().filename == "Missing.wbs" &&
               std::string(missingSemicolon.errors[0].what()).find("Expected ';'") != std::string::npos,
               "parser error contains filename and useful description");
    }

    const auto missingBrace = parse("void Main() { return;", "Brace.wbs");
    expect(!missingBrace.successful() &&
           std::string(missingBrace.errors[0].what()).find("Expected '}' to close block") != std::string::npos,
           "missing closing brace is reported");

    const auto unexpected = parse("else", "Unexpected.wbs");
    expect(!unexpected.successful() &&
           std::string(unexpected.errors[0].what()).find("Unexpected token 'else'") != std::string::npos,
           "unexpected token is reported");

    const auto invalidExpression = parse("int value = ;");
    expect(!invalidExpression.successful(), "invalid expression is reported");

    const auto recovered = parse("int first = ; int second = ; int third = 3;");
    expect(recovered.errors.size() == 2, "parser records multiple errors");
    expect(recovered.program->declarations.size() == 1 &&
           as<wobble::VariableDeclaration>(recovered.program->declarations[0].get()) != nullptr,
           "parser recovers and retains later valid declaration");
}

void testAstPrinter()
{
    const auto result = parse("void Test() { int result = 2 + 3 * 4; }");
    const std::string printed = wobble::printAst(*result.program);
    expect(printed.find("VariableDeclaration") != std::string::npos, "AST printer emits declarations");
    expect(printed.find("BinaryExpression (+)") != std::string::npos, "AST printer emits addition");
    expect(printed.find("BinaryExpression (*)") != std::string::npos, "AST printer emits multiplication");
}
} // namespace

int main()
{
    testEmptyAndDeclarations();
    testVariablesFunctionsAndLocations();
    testStatementsAndLoops();
    testExpressionPrecedenceAndAssignment();
    testUnaryCallsAndMembers();
    testArraysAndObjectCreation();
    testErrorsAndRecovery();
    testAstPrinter();

    if (failures != 0)
    {
        std::cerr << failures << " of " << assertions << " assertions failed.\n";
        return 1;
    }
    std::cout << "All " << assertions << " parser assertions passed.\n";
    return 0;
}
