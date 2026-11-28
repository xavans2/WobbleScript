#pragma once

#include <compare>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wobble::packages
{
struct SemanticVersion
{
    unsigned major = 0;
    unsigned minor = 0;
    unsigned patch = 0;
    std::string prerelease;
    std::string build;

    [[nodiscard]] static std::optional<SemanticVersion> parse(std::string_view text);
    [[nodiscard]] std::string string() const;
    [[nodiscard]] std::strong_ordering compare(const SemanticVersion& other) const;
};

class VersionConstraint final
{
public:
    [[nodiscard]] static std::optional<VersionConstraint> parse(std::string_view text,
                                                                std::string* error = nullptr);
    [[nodiscard]] bool accepts(const SemanticVersion& version) const;
    [[nodiscard]] const std::string& source() const noexcept { return source_; }

private:
    struct Comparator
    {
        enum class Operation { Equal, Greater, GreaterEqual, Less, LessEqual } operation;
        SemanticVersion version;
    };
    std::vector<std::vector<Comparator>> alternatives_;
    std::string source_;
};
} // namespace wobble::packages
