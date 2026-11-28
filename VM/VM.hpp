#pragma once

#include "CallFrame.hpp"
#include "RuntimeError.hpp"
#include "Stack.hpp"
#include "../Compiler/Bytecode/Bytecode.hpp"

#include <cstddef>
#include <cstdint>
#include <istream>
#include <ostream>
#include <unordered_map>
#include <variant>
#include <vector>

namespace wobble
{
struct VMOptions
{
    std::size_t maximumStackSize = 1'000'000;
    std::size_t maximumCallDepth = 1024;
};

class VirtualMachine final
{
public:
    explicit VirtualMachine(Bytecode bytecode,VMOptions options = {});
    VirtualMachine(Bytecode bytecode,std::istream& input,std::ostream& output,VMOptions options = {});
    [[nodiscard]] RuntimeValue run();

private:
    struct Object { std::uint32_t classId=0; std::vector<RuntimeValue> fields; };
    struct HeapEntry
    {
        HeapKind kind;
        std::variant<std::vector<RuntimeValue>,Object,std::vector<std::uint8_t>> contents;
    };

    [[nodiscard]] SourceLocation location(const Instruction& instruction) const;
    [[nodiscard]] const FunctionMetadata& metadata(std::uint32_t id,const SourceLocation& loc) const;
    [[nodiscard]] RuntimeValue pop(const SourceLocation& loc);
    [[nodiscard]] std::uint32_t operandIndex(const Instruction& instruction,std::size_t index) const;
    [[nodiscard]] HeapEntry& heapEntry(const RuntimeValue& value,HeapKind expected,const SourceLocation& loc);
    [[nodiscard]] const HeapEntry& heapEntry(const RuntimeValue& value,HeapKind expected,const SourceLocation& loc) const;
    [[nodiscard]] RuntimeValue allocate(HeapKind kind,HeapEntry entry,const SourceLocation& loc);
    void execute(const Instruction& instruction);
    void call(const Instruction& instruction);
    void returnFrom(const Instruction& instruction);
    void invokeNative(const FunctionMetadata& function,std::vector<RuntimeValue> arguments,
                      const SourceLocation& loc);
    [[nodiscard]] std::string stringify(const RuntimeValue& value,const SourceLocation& loc) const;
    [[nodiscard]] long double number(const RuntimeValue& value,const SourceLocation& loc) const;
    [[nodiscard]] bool equal(const RuntimeValue& left,const RuntimeValue& right,const SourceLocation& loc) const;
    [[nodiscard]] bool isTruthy(const RuntimeValue& value,const SourceLocation& loc) const;
    [[nodiscard]] RuntimeValue numericBinary(Opcode opcode,const RuntimeValue& left,
                                             const RuntimeValue& right,const SourceLocation& loc) const;
    [[nodiscard]] RuntimeValue readConstant(std::uint32_t id,const SourceLocation& loc) const;
    void pushFrame(std::uint32_t functionId,std::vector<RuntimeValue> arguments,
                   std::size_t operandBase,const SourceLocation& loc);

    Bytecode bytecode_;
    VMOptions options_;
    Stack stack_;
    std::istream* input_;
    std::ostream* output_;
    std::vector<CallFrame> frames_;
    std::vector<RuntimeValue> globals_;
    std::unordered_map<std::uint64_t,HeapEntry> heap_;
    std::uint64_t nextHeapId_=1;
    bool hasRun_=false;
    bool halted_=false;
    RuntimeValue result_;
    SourceLocation lastLocation_;
};
}
