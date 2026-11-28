#pragma once

#include <string>
#include <string_view>

namespace wobble
{
class TypeSystem final
{
public:
    [[nodiscard]] static bool isArray(std::string_view type) noexcept;
    [[nodiscard]] static bool isPointer(std::string_view type) noexcept;
    [[nodiscard]] static std::string pointerElementType(std::string_view type);
    [[nodiscard]] static std::string elementType(std::string_view type);
    [[nodiscard]] static bool isBuiltin(std::string_view type, bool allowVoid = false) noexcept;
    [[nodiscard]] static bool isNumeric(std::string_view type) noexcept;
    [[nodiscard]] static bool canAssign(std::string_view target, std::string_view source) noexcept;
    [[nodiscard]] static std::string numericPromotion(std::string_view left,
                                                     std::string_view right);
};
} // namespace wobble
