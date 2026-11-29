#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace wobble
{
enum class BraceStyle { Allman, KAndR };
enum class IndentStyle { Spaces, Tabs };

struct FormatterOptions
{
    IndentStyle indentStyle = IndentStyle::Spaces;
    std::size_t indentWidth = 4;
    BraceStyle braceStyle = BraceStyle::Allman;
    std::size_t maxLineLength = 120;
    std::size_t baseIndent = 0;
    bool wrapLines = false;
    bool spaceAroundOperators = true;
    bool spaceAfterComma = true;
    bool spaceInsideParentheses = false;
    bool blankLineBetweenDeclarations = true;
    bool finalNewline = true;
    bool sortImports = false;
};

struct FormatResult
{
    std::string text;
    std::vector<std::string> errors;
    [[nodiscard]] bool successful() const noexcept { return errors.empty(); }
};

class Formatter final
{
public:
    [[nodiscard]] static FormatResult format(const std::string& source,
                                             const std::string& filename,
                                             const FormatterOptions& options = {});
    [[nodiscard]] static FormatterOptions loadOptions(const std::string& json,
                                                       FormatterOptions defaults = {});
};
} // namespace wobble
