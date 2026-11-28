#pragma once

#include "Opcode.hpp"
#include "../Parser/AST.hpp"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace wobble
{
inline constexpr std::uint16_t WbcFormatVersion = 1;
inline constexpr std::uint32_t NoFunction = UINT32_MAX;

enum class ConstantKind : std::uint8_t { Integer = 1, Float, Double, Boolean, String, Null, Character };
using ConstantValue = std::variant<std::int64_t, float, double, bool, std::uint32_t, std::monostate>;

struct BytecodeConstant
{
    ConstantKind kind = ConstantKind::Null;
    ConstantValue value;
};

struct Instruction
{
    Opcode opcode = Opcode::Pop;
    std::vector<std::int64_t> operands;
    std::uint32_t line = 1;
    std::uint32_t column = 1;
    std::uint32_t sourceFile = 0;
};

struct GlobalMetadata
{
    std::uint32_t name = 0;
    std::uint32_t qualifiedName = 0;
    std::uint32_t type = 0;
    std::uint32_t slot = 0;
};

struct FieldMetadata
{
    std::uint32_t name = 0;
    std::uint32_t type = 0;
    std::uint32_t index = 0;
};

struct ClassMetadata
{
    std::uint32_t id = 0;
    std::uint32_t name = 0;
    std::uint32_t qualifiedName = 0;
    std::vector<FieldMetadata> fields;
};

struct FunctionMetadata
{
    std::uint32_t id = 0;
    std::uint32_t name = 0;
    std::uint32_t qualifiedName = 0;
    std::uint32_t nameSpace = 0;
    std::uint32_t className = 0;
    std::uint32_t returnType = 0;
    std::uint32_t startInstruction = 0;
    std::uint32_t instructionCount = 0;
    std::uint16_t parameterCount = 0;
    std::uint16_t localCount = 0;
    bool isNative = false;
    bool hasReceiver = false;
    bool variadic = false;
    std::vector<std::uint32_t> parameterNames;
    std::vector<std::uint32_t> parameterTypes;
};

struct Bytecode
{
    std::uint16_t version = WbcFormatVersion;
    bool mmEnabled = false;
    std::uint32_t entryFunctionId = NoFunction;
    std::vector<std::string> stringTable;
    std::vector<BytecodeConstant> constants;
    std::vector<GlobalMetadata> globals;
    std::vector<ClassMetadata> classes;
    std::vector<FunctionMetadata> functions;
    std::vector<Instruction> instructions;
};

struct BytecodeError : std::runtime_error
{
    explicit BytecodeError(std::string message, SourceLocation location = {});
    SourceLocation location;
    std::string description;
};
} // namespace wobble
