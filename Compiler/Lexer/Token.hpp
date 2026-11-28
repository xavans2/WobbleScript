#pragma once

#include "TokenType.hpp"

#include <cstddef>
#include <string>

namespace wobble
{
struct Token
{
    TokenType type;
    std::string value;
    std::string filename;
    std::size_t line;
    std::size_t column;

    [[nodiscard]] std::string toString() const;
};
} // namespace wobble
