#pragma once

#include "../Parser/AST.hpp"

#include <string>
#include <vector>

namespace wobble
{
class Scope;

enum class SymbolKind
{
    Variable,
    Constant,
    Function,
    Parameter,
    Class,
    Namespace,
    Field,
    Method
};

struct SymbolParameter
{
    std::string name;
    std::string type;
    SourceLocation location;
};

struct Symbol
{
    std::string name;
    SymbolKind kind = SymbolKind::Variable;
    std::string dataType;
    std::string returnType;
    SourceLocation location;
    AccessModifier access = AccessModifier::Default;
    bool isConstant = false;
    bool variadic = false;
    std::vector<SymbolParameter> parameters;
    Scope* associatedScope = nullptr;
};

[[nodiscard]] const char* symbolKindName(SymbolKind kind) noexcept;
} // namespace wobble
