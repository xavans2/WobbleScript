#include "Opcode.hpp"

namespace wobble
{
std::string_view opcodeName(const Opcode opcode) noexcept
{
    switch (opcode)
    {
    case Opcode::PushInt: return "PUSH_INT";
    case Opcode::PushFloat: return "PUSH_FLOAT";
    case Opcode::PushDouble: return "PUSH_DOUBLE";
    case Opcode::PushBool: return "PUSH_BOOL";
    case Opcode::PushString: return "PUSH_STRING";
    case Opcode::PushNull: return "PUSH_NULL";
    case Opcode::PushChar: return "PUSH_CHAR";
    case Opcode::LoadLocal: return "LOAD_LOCAL";
    case Opcode::StoreLocal: return "STORE_LOCAL";
    case Opcode::LoadGlobal: return "LOAD_GLOBAL";
    case Opcode::StoreGlobal: return "STORE_GLOBAL";
    case Opcode::Add: return "ADD";
    case Opcode::Sub: return "SUB";
    case Opcode::Mul: return "MUL";
    case Opcode::Div: return "DIV";
    case Opcode::Mod: return "MOD";
    case Opcode::Negate: return "NEGATE";
    case Opcode::Equal: return "EQUAL";
    case Opcode::NotEqual: return "NOT_EQUAL";
    case Opcode::Less: return "LESS";
    case Opcode::LessEqual: return "LESS_EQUAL";
    case Opcode::Greater: return "GREATER";
    case Opcode::GreaterEqual: return "GREATER_EQUAL";
    case Opcode::And: return "AND";
    case Opcode::Or: return "OR";
    case Opcode::Not: return "NOT";
    case Opcode::Jump: return "JUMP";
    case Opcode::JumpIfFalse: return "JUMP_IF_FALSE";
    case Opcode::JumpIfTrue: return "JUMP_IF_TRUE";
    case Opcode::Call: return "CALL";
    case Opcode::Return: return "RETURN";
    case Opcode::Pop: return "POP";
    case Opcode::Dup: return "DUP";
    case Opcode::NewObject: return "NEW_OBJECT";
    case Opcode::GetField: return "GET_FIELD";
    case Opcode::SetField: return "SET_FIELD";
    case Opcode::NewArray: return "NEW_ARRAY";
    case Opcode::ArrayGet: return "ARRAY_GET";
    case Opcode::ArraySet: return "ARRAY_SET";
    case Opcode::ArrayLength: return "ARRAY_LENGTH";
    case Opcode::Alloc: return "ALLOC";
    case Opcode::Free: return "FREE";
    case Opcode::ConvertFloat: return "CONVERT_FLOAT";
    case Opcode::ConvertDouble: return "CONVERT_DOUBLE";
    case Opcode::Halt: return "HALT";
    case Opcode::NewPointer: return "NEW_POINTER";
    case Opcode::LoadPointer: return "LOAD_POINTER";
    case Opcode::StorePointer: return "STORE_POINTER";
    case Opcode::Dereference: return "DEREFERENCE";
    case Opcode::PointerCompare: return "POINTER_COMPARE";
    case Opcode::VectorComponent: return "VECTOR_COMPONENT";
    }
    return "UNKNOWN";
}

std::string_view opcodeStackEffect(const Opcode opcode) noexcept
{
    switch (opcode)
    {
    case Opcode::PushInt: case Opcode::PushFloat: case Opcode::PushDouble:
    case Opcode::PushBool: case Opcode::PushString: case Opcode::PushNull:
    case Opcode::PushChar: case Opcode::LoadLocal: case Opcode::LoadGlobal:
    case Opcode::NewObject:
        return "push 1";
    case Opcode::StoreLocal: case Opcode::StoreGlobal: case Opcode::Pop: case Opcode::Free:
        return "pop 1";
    case Opcode::Add: case Opcode::Sub: case Opcode::Mul: case Opcode::Div: case Opcode::Mod:
    case Opcode::Equal: case Opcode::NotEqual: case Opcode::Less: case Opcode::LessEqual:
    case Opcode::Greater: case Opcode::GreaterEqual: case Opcode::And: case Opcode::Or:
        return "pop 2, push 1";
    case Opcode::Negate: case Opcode::Not: case Opcode::ConvertFloat: case Opcode::ConvertDouble:
    case Opcode::VectorComponent:
        return "pop 1, push 1";
    case Opcode::Jump: return "no change (control transfer)";
    case Opcode::Halt: return "stop VM execution";
    case Opcode::NewPointer: return "pop elementCount when not wrapping an object; push manual pointer";
    case Opcode::LoadPointer: case Opcode::Dereference: return "pop pointer, push pointed value";
    case Opcode::StorePointer: return "pop value and pointer, push assigned value";
    case Opcode::PointerCompare: return "pop two pointers, push bool";
    case Opcode::Return: return "pop return value when operand is 1; transfer control";
    case Opcode::JumpIfFalse: case Opcode::JumpIfTrue: return "pop 1";
    case Opcode::Call: return "pop argc, push result when non-void";
    case Opcode::Alloc: return "pop byteCount, push pointer handle";
    case Opcode::Dup: return "pop 1, push 2 copies";
    case Opcode::GetField: return "pop object, push field";
    case Opcode::SetField: return "pop object and value, push assigned value";
    case Opcode::NewArray: return "pop operand elementCount values, push array";
    case Opcode::ArrayGet: return "pop array and index, push element";
    case Opcode::ArraySet: return "pop array, index and value, push assigned value";
    case Opcode::ArrayLength: return "pop array, push length";
    }
    return "unspecified";
}

bool isValidOpcode(const std::uint8_t value) noexcept
{
    return value >= static_cast<std::uint8_t>(Opcode::PushInt) &&
           value <= static_cast<std::uint8_t>(Opcode::VectorComponent);
}
} // namespace wobble
