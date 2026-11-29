#pragma once

#include "RuntimeValue.hpp"
#include "../Compiler/Parser/AST.hpp"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace wobble
{
struct CallFrame
{
    std::uint32_t functionId = 0;
    std::size_t instructionPointer = 0;
    std::size_t instructionStart = 0;
    std::size_t instructionEnd = 0;
    std::size_t returnInstructionPointer = 0;
    std::size_t operandStackBase = 0;
    std::uint64_t profileStartedAt = 0;
    std::uint64_t profileChildNanoseconds = 0;
    std::vector<RuntimeValue> locals;
    SourceLocation callSite;
};
}
