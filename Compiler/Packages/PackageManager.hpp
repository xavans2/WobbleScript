#pragma once

#include <string>
#include <vector>

namespace wobble::packages
{
class PackageManager final
{
public:
    [[nodiscard]] int run(const std::vector<std::string>& arguments) const;
};
} // namespace wobble::packages
