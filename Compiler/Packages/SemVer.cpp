#include "SemVer.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <sstream>
#include <vector>

namespace wobble::packages
{
namespace
{
bool numeric(std::string_view text, unsigned& value)
{
    if (text.empty() || (text.size() > 1 && text.front() == '0')) return false;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

std::vector<std::string> split(std::string_view text, const char delimiter)
{
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= text.size())
    {
        const auto end = text.find(delimiter, start);
        parts.emplace_back(text.substr(start, end == std::string_view::npos ? end : end - start));
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return parts;
}

std::strong_ordering compareIdentifiers(std::string_view left, std::string_view right)
{
    const auto a = split(left, '.');
    const auto b = split(right, '.');
    for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i)
    {
        const bool aNumeric = !a[i].empty() && std::all_of(a[i].begin(), a[i].end(), ::isdigit);
        const bool bNumeric = !b[i].empty() && std::all_of(b[i].begin(), b[i].end(), ::isdigit);
        if (aNumeric && bNumeric)
        {
            const auto trimZeroes = [](const std::string& value) -> std::string_view
            {
                std::size_t start = value.find_first_not_of('0');
                return start == std::string::npos ? std::string_view(value).substr(value.size() - 1)
                                                  : std::string_view(value).substr(start);
            };
            const auto av = trimZeroes(a[i]), bv = trimZeroes(b[i]);
            if (av.size() != bv.size()) return av.size() < bv.size() ? std::strong_ordering::less : std::strong_ordering::greater;
            if (av != bv) return av < bv ? std::strong_ordering::less : std::strong_ordering::greater;
        }
        else if (aNumeric != bNumeric) return aNumeric ? std::strong_ordering::less : std::strong_ordering::greater;
        else if (a[i] != b[i]) return a[i] < b[i] ? std::strong_ordering::less : std::strong_ordering::greater;
    }
    if (a.size() == b.size()) return std::strong_ordering::equal;
    return a.size() < b.size() ? std::strong_ordering::less : std::strong_ordering::greater;
}

std::optional<SemanticVersion> parsePartial(std::string token, const bool fillMissing)
{
    while (!token.empty() && (token.front() == 'v' || token.front() == '=')) token.erase(token.begin());
    if (token.empty()) return std::nullopt;
    const auto plus = token.find('+');
    std::string build;
    if (plus != std::string::npos) { build = token.substr(plus + 1); token.resize(plus); }
    const auto dash = token.find('-');
    std::string prerelease;
    if (dash != std::string::npos) { prerelease = token.substr(dash + 1); token.resize(dash); }
    const auto pieces = split(token, '.');
    if (pieces.empty() || pieces.size() > 3) return std::nullopt;
    SemanticVersion result;
    unsigned* values[] = {&result.major, &result.minor, &result.patch};
    for (std::size_t i = 0; i < pieces.size(); ++i)
        if (pieces[i] == "*" || pieces[i] == "x" || pieces[i] == "X") return std::nullopt;
        else if (!numeric(pieces[i], *values[i])) return std::nullopt;
    if (!fillMissing && pieces.size() != 3) return std::nullopt;
    result.prerelease = std::move(prerelease);
    result.build = std::move(build);
    return result;
}

bool wildcardToken(const std::string& token)
{
    return token == "*" || token == "x" || token == "X" || token.find(".*") != std::string::npos ||
           token.find(".x") != std::string::npos || token.find(".X") != std::string::npos;
}
} // namespace

std::optional<SemanticVersion> SemanticVersion::parse(const std::string_view text)
{
    if(text.starts_with('v')||text.starts_with('='))return std::nullopt;
    const auto parsed = parsePartial(std::string(text), false);
    if (!parsed) return std::nullopt;
    const auto validIdentifiers = [](std::string_view value, const bool prerelease)
    {
        if (value.empty()) return false;
        for (const auto& id : split(value, '.'))
        {
            if (id.empty()) return false;
            for (const unsigned char ch : id)
                if (!std::isalnum(ch) && ch != '-') return false;
            if (prerelease && id.size() > 1 && id.front() == '0' &&
                std::all_of(id.begin(), id.end(), ::isdigit)) return false;
        }
        return true;
    };
    if ((!parsed->prerelease.empty() && !validIdentifiers(parsed->prerelease, true)) ||
        (!parsed->build.empty() && !validIdentifiers(parsed->build, false))) return std::nullopt;
    return parsed;
}

std::string SemanticVersion::string() const
{
    std::string result = std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
    if (!prerelease.empty()) result += "-" + prerelease;
    if (!build.empty()) result += "+" + build;
    return result;
}

std::strong_ordering SemanticVersion::compare(const SemanticVersion& other) const
{
    if (major != other.major) return major < other.major ? std::strong_ordering::less : std::strong_ordering::greater;
    if (minor != other.minor) return minor < other.minor ? std::strong_ordering::less : std::strong_ordering::greater;
    if (patch != other.patch) return patch < other.patch ? std::strong_ordering::less : std::strong_ordering::greater;
    if (prerelease.empty() != other.prerelease.empty()) return prerelease.empty() ? std::strong_ordering::greater : std::strong_ordering::less;
    return compareIdentifiers(prerelease, other.prerelease);
}

std::optional<VersionConstraint> VersionConstraint::parse(const std::string_view input, std::string* error)
{
    VersionConstraint result;
    result.source_ = std::string(input);
    std::string text(input);
    if (text.empty()) text = "*";
    std::size_t altStart = 0;
    while (altStart <= text.size())
    {
        const auto altEnd = text.find("||", altStart);
        std::string alternative = text.substr(altStart, altEnd == std::string::npos ? altEnd : altEnd - altStart);
        std::istringstream stream(alternative);
        std::string token;
        std::vector<Comparator> comparators;
        while (stream >> token)
        {
            if (wildcardToken(token))
            {
                const auto wildcard = token.find_first_of("xX*");
                if (wildcard == 0) continue;
                std::string prefix = token.substr(0, wildcard - 1);
                const auto parts = split(prefix, '.');
                if (parts.size() == 1)
                {
                    unsigned major = 0;
                    if (!numeric(parts[0], major)) { if (error) *error = "invalid wildcard constraint '" + token + "'"; return std::nullopt; }
                    comparators.push_back({Comparator::Operation::GreaterEqual, {major, 0, 0, {}, {}}});
                    comparators.push_back({Comparator::Operation::Less, {major + 1, 0, 0, {}, {}}});
                }
                else
                {
                    unsigned major = 0, minor = 0;
                    if (parts.size() != 2 || !numeric(parts[0], major) || !numeric(parts[1], minor))
                    { if (error) *error = "invalid wildcard constraint '" + token + "'"; return std::nullopt; }
                    comparators.push_back({Comparator::Operation::GreaterEqual, {major, minor, 0, {}, {}}});
                    comparators.push_back({Comparator::Operation::Less, {major, minor + 1, 0, {}, {}}});
                }
                continue;
            }
            std::string op;
            std::size_t length = 0;
            for (const std::string candidate : {">=", "<=", ">", "<", "=", "^", "~"})
                if (token.starts_with(candidate)) { op = candidate; length = candidate.size(); break; }
            std::string versionText = token.substr(length);
            const bool partialAllowed = op == "^" || op == "~" || versionText.find('.') != std::string::npos;
            const auto version = parsePartial(versionText, partialAllowed);
            if (!version)
            { if (error) *error = "invalid semantic version constraint '" + token + "'"; return std::nullopt; }
            if (op == "^" || op == "~")
            {
                comparators.push_back({Comparator::Operation::GreaterEqual, *version});
                SemanticVersion upper = *version;
                upper.prerelease.clear(); upper.build.clear();
                if (op == "~") { if (std::count(versionText.begin(),versionText.end(),'.') == 0) ++upper.major, upper.minor = 0; else ++upper.minor; }
                else if (version->major > 0) ++upper.major, upper.minor = 0, upper.patch = 0;
                else if (version->minor > 0) ++upper.minor, upper.patch = 0;
                else ++upper.patch;
                comparators.push_back({Comparator::Operation::Less, upper});
            }
            else
            {
                Comparator::Operation operation = Comparator::Operation::Equal;
                if (op == ">") operation = Comparator::Operation::Greater;
                else if (op == ">=") operation = Comparator::Operation::GreaterEqual;
                else if (op == "<") operation = Comparator::Operation::Less;
                else if (op == "<=") operation = Comparator::Operation::LessEqual;
                comparators.push_back({operation, *version});
            }
        }
        result.alternatives_.push_back(std::move(comparators));
        if (altEnd == std::string::npos) break;
        altStart = altEnd + 2;
    }
    return result;
}

bool VersionConstraint::accepts(const SemanticVersion& version) const
{
    for (const auto& alternative : alternatives_)
    {
        bool accepted = true;
        if(!version.prerelease.empty())
        {
            const bool explicitlyReferenced=std::any_of(alternative.begin(),alternative.end(),[&](const Comparator& comparator)
            {return !comparator.version.prerelease.empty()&&comparator.version.major==version.major&&comparator.version.minor==version.minor&&comparator.version.patch==version.patch;});
            if(!explicitlyReferenced)continue;
        }
        for (const auto& comparator : alternative)
        {
            const auto order = version.compare(comparator.version);
            switch (comparator.operation)
            {
                case Comparator::Operation::Equal: accepted = order == 0; break;
                case Comparator::Operation::Greater: accepted = order > 0; break;
                case Comparator::Operation::GreaterEqual: accepted = order >= 0; break;
                case Comparator::Operation::Less: accepted = order < 0; break;
                case Comparator::Operation::LessEqual: accepted = order <= 0; break;
            }
            if (!accepted) break;
        }
        if (accepted) return true;
    }
    return false;
}
} // namespace wobble::packages
