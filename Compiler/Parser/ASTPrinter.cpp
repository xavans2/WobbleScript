#include "AST.hpp"

#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace wobble
{
namespace
{
struct Child
{
    std::string label;
    const Node* node = nullptr;
};

std::string displayString(const std::string& value)
{
    std::string result;
    result.reserve(value.size());
    for (const char character : value)
    {
        switch (character)
        {
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        case '\t': result += "\\t"; break;
        case '\\': result += "\\\\"; break;
        case '"': result += "\\\""; break;
        default: result += character; break;
        }
    }
    return result;
}

std::string nodeLabel(const Node& node)
{
    if (dynamic_cast<const Program*>(&node)) return "Program";
    if (const auto* value = dynamic_cast<const NamespaceDeclaration*>(&node))
        return "NamespaceDeclaration (" + value->name + ")";
    if (const auto* value = dynamic_cast<const UsingDeclaration*>(&node))
        return "UsingDeclaration (" + value->name + ")";
    if (const auto* value = dynamic_cast<const ImportDeclaration*>(&node))
        return "ImportDeclaration (" + value->path + (value->alias?" as "+value->alias->name:"") + ")";
    if (const auto* value = dynamic_cast<const ClassDeclaration*>(&node))
        return "ClassDeclaration (" + value->name + ")";
    if (const auto* value = dynamic_cast<const FunctionDeclaration*>(&node))
        return "FunctionDeclaration (" + value->name + ")";
    if (dynamic_cast<const VariableDeclaration*>(&node)) return "VariableDeclaration";
    if (dynamic_cast<const BlockStatement*>(&node)) return "BlockStatement";
    if (dynamic_cast<const ExpressionStatement*>(&node)) return "ExpressionStatement";
    if (dynamic_cast<const IfStatement*>(&node)) return "IfStatement";
    if (dynamic_cast<const WhileStatement*>(&node)) return "WhileStatement";
    if (dynamic_cast<const ForStatement*>(&node)) return "ForStatement";
    if (dynamic_cast<const ReturnStatement*>(&node)) return "ReturnStatement";
    if (dynamic_cast<const DeleteStatement*>(&node)) return "DeleteStatement";
    if (dynamic_cast<const WmOnQuitStatement*>(&node)) return "WmOnQuitStatement";
    if (dynamic_cast<const BreakStatement*>(&node)) return "BreakStatement";
    if (dynamic_cast<const ContinueStatement*>(&node)) return "ContinueStatement";
    if (const auto* value = dynamic_cast<const AssignmentExpression*>(&node))
        return "AssignmentExpression (" + value->op + ")";
    if (const auto* value = dynamic_cast<const BinaryExpression*>(&node))
        return "BinaryExpression (" + value->op + ")";
    if (const auto* value = dynamic_cast<const UnaryExpression*>(&node))
        return std::string("UnaryExpression (") + (value->isPostfix ? "postfix " : "prefix ") +
               value->op + ")";
    if (const auto* value = dynamic_cast<const LiteralExpression*>(&node))
    {
        const bool stringLike = value->literalType == TokenType::StringLiteral ||
                                value->literalType == TokenType::CharLiteral;
        return "Literal (" + (stringLike ? "\"" + displayString(value->value) + "\"" :
                              value->value) + ")";
    }
    if (const auto* value = dynamic_cast<const IdentifierExpression*>(&node))
        return "IdentifierExpression (" + value->name + ")";
    if (dynamic_cast<const FunctionCallExpression*>(&node)) return "FunctionCallExpression";
    if (const auto* value = dynamic_cast<const MemberAccessExpression*>(&node))
        return std::string("MemberAccessExpression (") + (value->throughPointer ? "->" : ".") + value->member + ")";
    if (dynamic_cast<const ArrayAccessExpression*>(&node)) return "ArrayAccessExpression";
    if (const auto* value = dynamic_cast<const NewExpression*>(&node))
        return "NewExpression (" + value->typeName + ")";
    if (dynamic_cast<const ArrayInitializerExpression*>(&node)) return "ArrayInitializerExpression";
    return "UnknownNode";
}

std::vector<Child> childrenOf(const Node& node)
{
    std::vector<Child> children;
    const auto addNode = [&children](std::string label, const Node* child)
    {
        if (child != nullptr)
        {
            children.push_back(Child{std::move(label), child});
        }
    };
    const auto addLeaf = [&children](std::string label)
    {
        children.push_back(Child{std::move(label), nullptr});
    };

    if (const auto* value = dynamic_cast<const Program*>(&node))
    {
        for (const auto& declaration : value->declarations)
            addNode(nodeLabel(*declaration), declaration.get());
    }
    else if (const auto* value = dynamic_cast<const NamespaceDeclaration*>(&node))
    {
        for (const auto& declaration : value->declarations)
            addNode(nodeLabel(*declaration), declaration.get());
    }
    else if (const auto* value = dynamic_cast<const ClassDeclaration*>(&node))
    {
        if(value->access!=AccessModifier::Default)addLeaf(std::string("Access: ")+accessModifierName(value->access));
        for (const auto& field : value->fields) addNode(nodeLabel(*field), field.get());
        for (const auto& method : value->methods) addNode(nodeLabel(*method), method.get());
    }
    else if (const auto* value = dynamic_cast<const FunctionDeclaration*>(&node))
    {
        addLeaf("Return type: " + value->returnType);
        if (value->access != AccessModifier::Default)
            addLeaf(std::string("Access: ") + accessModifierName(value->access));
        for (const Parameter& parameter : value->parameters)
            addLeaf("Parameter: " + parameter.type + " " + parameter.name);
        addNode("Body", value->body.get());
    }
    else if (const auto* value = dynamic_cast<const ImportDeclaration*>(&node))
    {
        addLeaf("Target: " + value->resolvedModule + (value->resolvedSymbol.empty()?"":"."+value->resolvedSymbol));
    }
    else if (const auto* value = dynamic_cast<const VariableDeclaration*>(&node))
    {
        addLeaf("Type: " + value->type);
        addLeaf("Name: " + value->name);
        if (value->access != AccessModifier::Default)
            addLeaf(std::string("Access: ") + accessModifierName(value->access));
        if (value->isConstant) addLeaf("Constant: true");
        if (value->initializer) addNode("Initializer", value->initializer.get());
    }
    else if (const auto* value = dynamic_cast<const BlockStatement*>(&node))
    {
        for (const auto& statement : value->statements)
            addNode(nodeLabel(*statement), statement.get());
    }
    else if (const auto* value = dynamic_cast<const WmOnQuitStatement*>(&node))
    {
        addNode("Handler", value->body.get());
    }
    else if (const auto* value = dynamic_cast<const ExpressionStatement*>(&node))
    {
        addNode("Expression", value->expression.get());
    }
    else if (const auto* value = dynamic_cast<const IfStatement*>(&node))
    {
        addNode("Condition", value->condition.get());
        addNode("Then", value->thenBranch.get());
        addNode("Else", value->elseBranch.get());
    }
    else if (const auto* value = dynamic_cast<const WhileStatement*>(&node))
    {
        addNode("Condition", value->condition.get());
        addNode("Body", value->body.get());
    }
    else if (const auto* value = dynamic_cast<const ForStatement*>(&node))
    {
        addNode("Initializer", value->initializer.get());
        addNode("Condition", value->condition.get());
        addNode("Increment", value->increment.get());
        addNode("Body", value->body.get());
    }
    else if (const auto* value = dynamic_cast<const ReturnStatement*>(&node))
    {
        addNode("Value", value->value.get());
    }
    else if (const auto* value=dynamic_cast<const DeleteStatement*>(&node))
    {
        addNode("Target",value->target.get());
    }
    else if (const auto* value = dynamic_cast<const AssignmentExpression*>(&node))
    {
        addNode("Target", value->target.get());
        addNode("Value", value->value.get());
    }
    else if (const auto* value = dynamic_cast<const BinaryExpression*>(&node))
    {
        addNode("Left", value->left.get());
        addNode("Right", value->right.get());
    }
    else if (const auto* value = dynamic_cast<const UnaryExpression*>(&node))
    {
        addNode("Operand", value->operand.get());
    }
    else if (const auto* value = dynamic_cast<const FunctionCallExpression*>(&node))
    {
        addNode("Callee", value->callee.get());
        for (const auto& argument : value->arguments)
            addNode(nodeLabel(*argument), argument.get());
    }
    else if (const auto* value = dynamic_cast<const MemberAccessExpression*>(&node))
    {
        addNode("Object", value->object.get());
    }
    else if (const auto* value = dynamic_cast<const ArrayAccessExpression*>(&node))
    {
        addNode("Array", value->array.get());
        addNode("Index", value->index.get());
    }
    else if (const auto* value = dynamic_cast<const NewExpression*>(&node))
    {
        if(value->pointerAllocation)addLeaf("Pointer allocation");
        if(value->arraySize)addNode("Element count",value->arraySize.get());
        for (const auto& argument : value->arguments)
            addNode(nodeLabel(*argument), argument.get());
    }
    else if (const auto* value = dynamic_cast<const ArrayInitializerExpression*>(&node))
    {
        for (const auto& element : value->elements)
            addNode(nodeLabel(*element), element.get());
    }
    return children;
}

void writeLine(std::ostringstream& output, const std::string& prefix,
               const bool isLast, const bool isRoot, const std::string& label)
{
    if (isRoot)
    {
        output << label << '\n';
        return;
    }
    output << prefix << (isLast ? "└── " : "├── ") << label << '\n';
}

void writeNode(std::ostringstream& output, const Node& node, const std::string& label,
               const std::string& prefix, const bool isLast, const bool isRoot)
{
    writeLine(output, prefix, isLast, isRoot, label);
    const std::vector<Child> children = childrenOf(node);
    const std::string childPrefix = isRoot ? prefix : prefix + (isLast ? "    " : "│   ");
    for (std::size_t index = 0; index < children.size(); ++index)
    {
        const Child& child = children[index];
        const bool childIsLast = index + 1 == children.size();
        if (child.node == nullptr)
        {
            writeLine(output, childPrefix, childIsLast, false, child.label);
        }
        else
        {
            const std::string label = child.label == nodeLabel(*child.node)
                ? child.label
                : child.label + ": " + nodeLabel(*child.node);
            writeNode(output, *child.node, label, childPrefix, childIsLast, false);
        }
    }
}
} // namespace

std::string printAst(const Program& program)
{
    std::ostringstream output;
    writeNode(output, program, nodeLabel(program), "", true, true);
    return output.str();
}
} // namespace wobble
