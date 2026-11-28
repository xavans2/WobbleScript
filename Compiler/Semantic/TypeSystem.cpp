#include "TypeSystem.hpp"
#include "../../Library/StandardLibrary.hpp"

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
    return StandardLibrary::isBuiltinType(base,allowVoid);
}

bool TypeSystem::isNumeric(const std::string_view type) noexcept
{
    return !isArray(type) && !isPointer(type) && (type == "int" || type == "int8" ||
           type == "int16" || type == "int32" || type == "int64" || type == "float" || type == "double");
}

bool TypeSystem::canAssign(const std::string_view target, const std::string_view source) noexcept
{
    if (target == source || source == "<unknown>" || target == "<unknown>")
    {
        return true;
    }
    if (target == "var" || target == "any" || source == "var" || source == "any")
    {
        return source != "void";
    }
    const auto integerWidth=[](const std::string_view value)->int
    {if(value=="int8")return 8;if(value=="int16")return 16;if(value=="int32")return 32;if(value=="int"||value=="int64")return 64;return 0;};
    const int targetWidth=integerWidth(target),sourceWidth=integerWidth(source);
    if(targetWidth&&sourceWidth&&targetWidth>=sourceWidth)return true;
    if (target == "float" && isNumeric(source) && source != "double")
    {
        return true;
    }
    return target == "double" && isNumeric(source);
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
    if(left.starts_with("int")||right.starts_with("int"))return "int64";
    return "int";
}
} // namespace wobble
