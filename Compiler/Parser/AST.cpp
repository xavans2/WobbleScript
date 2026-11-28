#include "AST.hpp"

namespace wobble
{
const char* accessModifierName(const AccessModifier access) noexcept
{
    switch (access)
    {
    case AccessModifier::Default: return "default";
    case AccessModifier::Public: return "public";
    case AccessModifier::Private: return "private";
    }
    return "default";
}
} // namespace wobble
