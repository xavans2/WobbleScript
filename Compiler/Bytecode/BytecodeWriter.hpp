#pragma once

#include "Bytecode.hpp"

#include <filesystem>
#include <iosfwd>

namespace wobble
{
class BytecodeWriter final
{
public:
    static void write(const Bytecode& bytecode, std::ostream& output);
    static void writeFile(const Bytecode& bytecode, const std::filesystem::path& path);
};
} // namespace wobble
