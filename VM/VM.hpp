#pragma once

#include "CallFrame.hpp"
#include "RuntimeError.hpp"
#include "Stack.hpp"
#include "Memory/MemoryManager.hpp"
#include "Concurrency/Cancellation.hpp"
#include "../Runtime/Input/InputManager.hpp"
#include "../Compiler/Bytecode/Bytecode.hpp"
#include "Debugger/Debugger.hpp"
#include "Profiler/Profiler.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <istream>
#include <ostream>
#include <random>
#include <memory>
#include <optional>
#include <unordered_map>
#include <variant>
#include <vector>

namespace wobble
{
struct VMOptions
{
    std::size_t maximumStackSize = 1'000'000;
    std::size_t maximumCallDepth = 1024;
    std::size_t managedCollectionThreshold = 64;
    std::uint64_t executionContextId = 0;
    bool enablePlatformBackend = true;
    bool enableProfiler = false;
    CancellationToken cancellationToken;
};

class VirtualMachine final
{
public:
    explicit VirtualMachine(Bytecode bytecode,VMOptions options = {});
    VirtualMachine(Bytecode bytecode,std::istream& input,std::ostream& output,VMOptions options = {});
    VirtualMachine(std::shared_ptr<const Bytecode> bytecode,std::istream& input,
                   std::ostream& output,VMOptions options = {});
    [[nodiscard]] RuntimeValue run();
    [[nodiscard]] const MemoryStatistics& memoryStatistics() const noexcept { return memory_.statistics(); }
    void attachDebugger(DebuggerController* debugger);
    [[nodiscard]] DebugSnapshot debugSnapshot(std::string runtimeError = {}) const;
    [[nodiscard]] RuntimeValue evaluateDebugExpression(const std::string& expression,
                                                       std::size_t frameIndex = 0) const;
    [[nodiscard]] std::string formatDebugValue(const RuntimeValue& value) const;
    [[nodiscard]] const Bytecode& bytecode() const noexcept { return *bytecode_; }
    [[nodiscard]] std::optional<ProfileReport> profilerReport() const;
    [[nodiscard]] bool profilingEnabled() const noexcept { return static_cast<bool>(profiler_); }

private:
    struct QuickInstruction
    {
        enum class Kind : std::uint8_t { None, AddLocalInt64, SubLocalInt64, CompareLocalInt64Jump };
        Kind kind=Kind::None;
        std::uint32_t slot=0;
        std::int64_t immediate=0;
        Opcode comparison=Opcode::Equal;
        std::size_t target=0;
        std::uint32_t skipCount=0;
        std::size_t errorInstruction=0;
    };
    struct Object { std::uint32_t classId=0; std::vector<RuntimeValue> fields; };
    struct HeapEntry
    {
        HeapKind kind;
        std::variant<std::vector<RuntimeValue>,Object,std::vector<std::uint8_t>> contents;
    };
    struct PendingCallback { std::uint32_t functionId=NoFunction; std::vector<RuntimeValue> arguments; };

    [[nodiscard]] SourceLocation location(const Instruction& instruction) const;
    void setCurrentInstructionLocation(const Instruction& instruction);
    void prepareQuickInstructions();
    void executeQuickInstruction(const QuickInstruction& instruction,std::size_t bytecodeIndex);
    [[nodiscard]] const FunctionMetadata& metadata(std::uint32_t id,const SourceLocation& loc) const;
    [[nodiscard]] RuntimeValue pop(const SourceLocation& loc);
    [[nodiscard]] std::uint32_t operandIndex(const Instruction& instruction,std::size_t index,
                                             const SourceLocation& loc) const;
    [[nodiscard]] HeapEntry& heapEntry(const RuntimeValue& value,HeapKind expected,const SourceLocation& loc);
    [[nodiscard]] const HeapEntry& heapEntry(const RuntimeValue& value,HeapKind expected,const SourceLocation& loc) const;
    [[nodiscard]] RuntimeValue allocate(HeapKind kind,HeapEntry entry,const SourceLocation& loc,
                                        bool managed=false,std::string type="",std::size_t elementCount=0);
    [[nodiscard]] std::vector<RuntimeValue> gcRoots() const;
    [[nodiscard]] std::vector<RuntimeValue> heapChildren(std::uint64_t id) const;
    void collectGarbage(const SourceLocation& loc);
    void execute(const Instruction& instruction,const SourceLocation& loc);
    void call(const Instruction& instruction,const SourceLocation& loc);
    void returnFrom(const Instruction& instruction,const SourceLocation& loc);
    void invokeNative(const FunctionMetadata& function,std::vector<RuntimeValue> arguments,
                      const SourceLocation& loc);
    void pollInputEvents(const SourceLocation& loc);
    void pumpInputEvents(const SourceLocation& loc);
    void dispatchInputEvents(const SourceLocation& loc);
    template<bool Profiled> void executeLoop();
    [[nodiscard]] std::string stringify(const RuntimeValue& value,const SourceLocation& loc) const;
    [[nodiscard]] long double number(const RuntimeValue& value,const SourceLocation& loc) const;
    [[nodiscard]] bool equal(const RuntimeValue& left,const RuntimeValue& right,const SourceLocation& loc) const;
    [[nodiscard]] bool isTruthy(const RuntimeValue& value,const SourceLocation& loc) const;
    [[nodiscard]] RuntimeValue numericBinary(Opcode opcode,const RuntimeValue& left,
                                             const RuntimeValue& right,const SourceLocation& loc) const;
    [[nodiscard]] RuntimeValue readConstant(std::uint32_t id,const SourceLocation& loc) const;
    void finishActiveProfileFrames() noexcept;
    void pushFrame(std::uint32_t functionId,std::vector<RuntimeValue> arguments,
                   std::size_t operandBase,const SourceLocation& loc);

    std::shared_ptr<const Bytecode> bytecode_;
    VMOptions options_;
    std::vector<QuickInstruction> quickInstructions_;
    SourceLocation currentInstructionLocation_;
    std::uint32_t currentInstructionSourceFile_=UINT32_MAX;
    Stack stack_;
    std::istream* input_;
    std::ostream* output_;
    std::vector<CallFrame> frames_;
    std::vector<RuntimeValue> globals_;
    std::unordered_map<std::uint64_t,HeapEntry> heap_;
    MemoryManager memory_;
    std::unique_ptr<RuntimeProfiler> profiler_;
    InputManager inputManager_;
    std::uint32_t scrollCallbackId_=NoFunction;
    std::vector<std::uint32_t> quitCallbackIds_;
    std::uint32_t activeEventCallbackId_=NoFunction;
    std::deque<PendingCallback> pendingCallbacks_;
    std::mt19937_64 randomEngine_{std::random_device{}()};
    std::uint64_t nextHeapId_=1;
    bool hasRun_=false;
    bool halted_=false;
    RuntimeValue result_;
    SourceLocation lastLocation_;
    DebuggerController* debugger_ = nullptr;
    DebugExecutionPoint lastDebugPoint_;
    bool debuggerStop_ = false;
};
}
