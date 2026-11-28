#pragma once

#include "../Parser/AST.hpp"

#include <stdexcept>
#include <string>
#include <utility>

namespace wobble
{
class SemanticError final : public std::runtime_error
{
public:
    SemanticError(std::string code, std::string description, SourceLocation location)
        : std::runtime_error(format(code, description, location)),
          code_(std::move(code)), description_(std::move(description)),
          location_(std::move(location))
    {
    }

    [[nodiscard]] const std::string& code() const noexcept { return code_; }
    [[nodiscard]] const std::string& description() const noexcept { return description_; }
    [[nodiscard]] const SourceLocation& location() const noexcept { return location_; }

private:
    static std::string format(const std::string& code, const std::string& description,
                              const SourceLocation& location)
    {
        std::string message = "Semantic Error [" + code + "]:\n" + description;
        if (!location.filename.empty())
        {
            message += "\n\nFile: " + location.filename;
        }
        message += "\nLine: " + std::to_string(location.line);
        message += "\nColumn: " + std::to_string(location.column);
        return message;
    }

    std::string code_;
    std::string description_;
    SourceLocation location_;
};
} // namespace wobble
