#pragma once

#include "Bytecode.hpp"

#include <filesystem>
#include <iosfwd>

namespace wobble
{
class BytecodeReader final
{
public:
    [[nodiscard]] static Bytecode read(std::istream& input);
    [[nodiscard]] static Bytecode readFile(const std::filesystem::path& path);
};
} // namespace wobble
