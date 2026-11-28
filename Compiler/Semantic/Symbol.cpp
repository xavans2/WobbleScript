#include "Symbol.hpp"

namespace wobble
{
const char* symbolKindName(const SymbolKind kind) noexcept
{
    switch (kind)
    {
    case SymbolKind::Variable: return "variable";
    case SymbolKind::Constant: return "constant";
    case SymbolKind::Function: return "function";
    case SymbolKind::Parameter: return "parameter";
    case SymbolKind::Class: return "class";
    case SymbolKind::Namespace: return "namespace";
    case SymbolKind::Field: return "field";
    case SymbolKind::Method: return "method";
    }
    return "symbol";
}
} // namespace wobble
