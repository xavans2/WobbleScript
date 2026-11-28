#pragma once

#include "../Compiler/Parser/AST.hpp"

#include <stdexcept>
#include <string>

namespace wobble
{
class RuntimeError final : public std::runtime_error
{
public:
    RuntimeError(std::string message, SourceLocation location = {});
    [[nodiscard]] const SourceLocation& location() const noexcept { return location_; }
    [[nodiscard]] const std::string& description() const noexcept { return description_; }
private:
    SourceLocation location_;
    std::string description_;
};
}
