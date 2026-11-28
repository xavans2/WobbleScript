#pragma once

#include <cstdint>
#include <string_view>

namespace wobble
{
enum class Opcode : std::uint8_t
{
    PushInt = 1,
    PushFloat,
    PushDouble,
    PushBool,
    PushString,
    PushNull,
    PushChar,
    LoadLocal,
    StoreLocal,
    LoadGlobal,
    StoreGlobal,
    Add,
    Sub,
    Mul,
    Div,
    Mod,
    Negate,
    Equal,
    NotEqual,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    And,
    Or,
    Not,
    Jump,
    JumpIfFalse,
    JumpIfTrue,
    Call,
    Return,
    Pop,
    Dup,
    NewObject,
    GetField,
    SetField,
    NewArray,
    ArrayGet,
    ArraySet,
    ArrayLength,
    Alloc,
    Free,
    ConvertFloat,
    ConvertDouble,
    Halt,
    NewPointer,
    LoadPointer,
    StorePointer,
    Dereference,
    PointerCompare,
    VectorComponent
};

[[nodiscard]] std::string_view opcodeName(Opcode opcode) noexcept;
[[nodiscard]] std::string_view opcodeStackEffect(Opcode opcode) noexcept;
[[nodiscard]] bool isValidOpcode(std::uint8_t value) noexcept;
} // namespace wobble
