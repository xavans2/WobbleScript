#pragma once

#include "../Memory/Allocation.hpp"
#include "../../Compiler/Bytecode/Bytecode.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace wobble
{
struct FunctionProfile
{
    std::uint32_t functionId = 0;
    std::string name;
    std::uint64_t calls = 0;
    std::uint64_t inclusiveNanoseconds = 0;
    std::uint64_t exclusiveNanoseconds = 0;
    std::uint64_t minimumNanoseconds = UINT64_MAX;
    std::uint64_t maximumNanoseconds = 0;
    std::uint64_t loopBackEdges = 0;
};

struct OpcodeProfile
{
    Opcode opcode = Opcode::PushInt;
    std::uint64_t count = 0;
    std::uint64_t totalNanoseconds = 0;
};

struct OpcodePairProfile
{
    Opcode first = Opcode::PushInt;
    Opcode second = Opcode::PushInt;
    std::uint64_t count = 0;
};

struct ProfileReport
{
    std::uint32_t schemaVersion = 1;
    std::uint64_t totalRuntimeNanoseconds = 0;
    std::uint64_t instructionCount = 0;
    std::string threadId;
    std::vector<FunctionProfile> functions;
    std::vector<OpcodeProfile> opcodes;
    std::vector<OpcodePairProfile> opcodePairs;
    MemoryStatistics memory;
};

struct ProfileDisplayOptions
{
    bool functions = true;
    bool opcodes = true;
    bool memory = true;
    bool threads = true;
};

// One profiler belongs to one VM execution context and is mutated only by the
// thread running that context. Scheduler consumers copy the finished report
// under their context mutex; profiling never locks once per instruction.
class RuntimeProfiler final
{
public:
    explicit RuntimeProfiler(const Bytecode& bytecode);

    void beginExecution() noexcept;
    void endExecution() noexcept;
    [[nodiscard]] static std::uint64_t timestamp() noexcept { return nowNanoseconds(); }
    [[nodiscard]] std::uint64_t beginFunction(std::uint32_t functionId) noexcept;
    [[nodiscard]] std::uint64_t finishFunction(std::uint32_t functionId,
                                                std::uint64_t startedAt,
                                                std::uint64_t childNanoseconds) noexcept;
    void recordInstruction(Opcode opcode, std::uint64_t elapsedNanoseconds) noexcept;
    void recordLoopBackEdge(std::uint32_t functionId) noexcept;
    [[nodiscard]] ProfileReport snapshot(const MemoryStatistics& memory) const;

private:
    [[nodiscard]] static std::uint64_t nowNanoseconds() noexcept;

    std::uint64_t executionStartedAt_ = 0;
    std::uint64_t executionFinishedAt_ = 0;
    std::uint64_t instructionCount_ = 0;
    std::uint8_t previousOpcode_ = 0;
    std::vector<FunctionProfile> functions_;
    std::vector<OpcodeProfile> opcodes_;
    std::vector<std::uint64_t> opcodePairs_;
};

[[nodiscard]] std::string formatProfileReport(const ProfileReport& report,
                                              ProfileDisplayOptions options = {});
[[nodiscard]] std::string profileReportJson(const ProfileReport& report);
} // namespace wobble
