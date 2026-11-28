#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace wobble
{
struct StandardLibraryFunction
{
    std::string_view module;
    std::string_view nameSpace;
    std::string_view name;
    std::string_view returnType;
    std::vector<std::string_view> parameterTypes;
    bool variadic = false;
};

class StandardLibrary final
{
public:
    [[nodiscard]] static const std::vector<StandardLibraryFunction>& functions();
    [[nodiscard]] static bool isBuiltinType(std::string_view type, bool allowVoid = false) noexcept;
};
} // namespace wobble
