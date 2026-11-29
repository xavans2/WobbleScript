#pragma once

#include "../RuntimeValue.hpp"
#include "../Memory/Allocation.hpp"
#include "../../Compiler/Parser/AST.hpp"
#include "../../Compiler/Bytecode/Bytecode.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace wobble
{
enum class DebuggerState { Ready, Running, Paused, Stopped, Terminated, Exception };
enum class DebugAction { Continue, StepInto, StepOver, StepOut, Restart, Stop };

struct DebugBreakpoint
{
    std::uint32_t id = 0;
    std::string file;
    std::uint32_t line = 0;
    bool enabled = true;
    std::string condition;
    std::uint64_t hitCount = 0;
    std::uint64_t ignoreCount = 0;
};

struct DebugValueSnapshot
{
    std::string name;
    std::string type;
    std::string value;
    std::string scope;
    std::string address;
    bool managed = false;
};

struct DebugFrameSnapshot
{
    std::size_t index = 0;
    std::uint32_t functionId = NoFunction;
    std::string function;
    SourceLocation location;
    SourceLocation callSite;
    std::vector<DebugValueSnapshot> locals;
};

struct DebugAllocationSnapshot
{
    std::uint64_t id = 0;
    std::size_t bytes = 0;
    std::string type;
    std::size_t elementCount = 0;
    AllocationOwner owner = AllocationOwner::Manual;
    SourceLocation location;
};

struct DebugSnapshot
{
    DebuggerState state = DebuggerState::Ready;
    std::uint64_t executionContextId = 0;
    std::string workerThreadId;
    std::size_t instructionIndex = 0;
    std::uint64_t instructionOffset = 0;
    SourceLocation location;
    std::string function;
    Opcode opcode = Opcode::Halt;
    std::vector<std::string> operands;
    std::vector<std::string> operandStack;
    std::vector<DebugFrameSnapshot> callStack;
    std::vector<DebugValueSnapshot> globals;
    MemoryStatistics memory;
    std::vector<DebugAllocationSnapshot> allocations;
    std::string runtimeError;
};

struct DebugExecutionPoint
{
    std::size_t instructionIndex = 0;
    std::size_t callDepth = 0;
    std::uint32_t functionId = NoFunction;
    SourceLocation location;
};

class DebuggerController final
{
public:
    using PauseHandler = std::function<DebugAction(const DebugSnapshot&)>;
    using ConditionEvaluator = std::function<bool(const std::string&)>;

    std::uint32_t addBreakpoint(std::string file, std::uint32_t line,
                                std::string condition = {}, std::uint64_t ignoreCount = 0);
    [[nodiscard]] bool removeBreakpoint(std::uint32_t id);
    [[nodiscard]] bool setBreakpointEnabled(std::uint32_t id, bool enabled);
    [[nodiscard]] std::vector<DebugBreakpoint> breakpoints() const;
    void clearBreakpointCounters();
    void resetForRestart();
    void setPauseHandler(PauseHandler handler);
    void requestPause() noexcept;
    void resume(DebugAction action = DebugAction::Continue);
    [[nodiscard]] bool waitUntilPaused(std::chrono::milliseconds timeout);
    [[nodiscard]] DebuggerState state() const noexcept;
    [[nodiscard]] DebugSnapshot snapshot() const;
    [[nodiscard]] bool restartRequested() const noexcept;

    [[nodiscard]] bool shouldPause(const DebugExecutionPoint& point,
                                  const ConditionEvaluator& evaluateCondition);
    [[nodiscard]] DebugAction pause(const DebugSnapshot& snapshot,
                                    const DebugExecutionPoint& point);
    void setState(DebuggerState state);

private:
    static std::string normalizeFile(const std::string& file);

    mutable std::mutex mutex_;
    std::condition_variable condition_;
    std::vector<DebugBreakpoint> breakpoints_;
    std::unordered_map<std::string,std::string> normalizedFiles_;
    PauseHandler pauseHandler_;
    DebugSnapshot snapshot_;
    DebuggerState state_ = DebuggerState::Ready;
    DebugAction resumedAction_ = DebugAction::Continue;
    std::atomic_bool pauseRequested_{false};
    std::atomic_bool instructionChecksEnabled_{false};
    bool resumeReady_ = false;
    bool restartRequested_ = false;
    std::uint32_t nextBreakpointId_ = 1;
    std::uint64_t instructionTick_ = 0;
    std::uint64_t stepAfterTick_ = 0;
    DebugAction stepMode_ = DebugAction::Continue;
    DebugExecutionPoint stepOrigin_;
    DebugExecutionPoint lastBreakpointPoint_;
    std::string lastBreakpointFile_;
    std::string pendingBreakpointFile_;
    bool hasLastBreakpointPoint_ = false;
    bool pendingBreakpointPause_ = false;
};
} // namespace wobble
