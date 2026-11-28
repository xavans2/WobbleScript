#include "TypeSystem.hpp"

namespace wobble
{
bool TypeSystem::isArray(const std::string_view type) noexcept
{
    return type.size() >= 2 && type.substr(type.size() - 2) == "[]";
}

bool TypeSystem::isPointer(const std::string_view type) noexcept
{return !type.empty()&&type.back()=='*';}
std::string TypeSystem::pointerElementType(const std::string_view type)
{return isPointer(type)?std::string(type.substr(0,type.size()-1)):std::string{};}

std::string TypeSystem::elementType(const std::string_view type)
{
    if (!isArray(type))
    {
        return {};
    }
    return std::string(type.substr(0, type.size() - 2));
}

bool TypeSystem::isBuiltin(const std::string_view type, const bool allowVoid) noexcept
{
    std::string_view base = type;
    if (isArray(base))
    {
        base = base.substr(0, base.size() - 2);
    }
    while(isPointer(base))base=base.substr(0,base.size()-1);
    return base == "int" || base == "float" || base == "double" || base == "bool" ||
           base == "string" || base == "char" || (allowVoid && base == "void");
}

bool TypeSystem::isNumeric(const std::string_view type) noexcept
{
    return !isArray(type) && !isPointer(type) && (type == "int" || type == "float" || type == "double");
}

bool TypeSystem::canAssign(const std::string_view target, const std::string_view source) noexcept
{
    if (target == source || source == "<unknown>" || target == "<unknown>")
    {
        return true;
    }
    if (target == "any")
    {
        return source != "void";
    }
    if (target == "float" && source == "int")
    {
        return true;
    }
    return target == "double" && (source == "int" || source == "float");
}

std::string TypeSystem::numericPromotion(const std::string_view left,
                                         const std::string_view right)
{
    if (!isNumeric(left) || !isNumeric(right))
    {
        return {};
    }
    if (left == "double" || right == "double") return "double";
    if (left == "float" || right == "float") return "float";
    return "int";
}
} // namespace wobble
