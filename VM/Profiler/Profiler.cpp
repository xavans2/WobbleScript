#include "Profiler.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <iomanip>
#include <limits>
#include <sstream>
#include <thread>

namespace wobble
{
namespace
{
constexpr std::size_t OpcodeSlots = static_cast<std::size_t>(Opcode::VectorComponent) + 1;
constexpr std::size_t PairSlots = OpcodeSlots * OpcodeSlots;

std::string jsonEscape(const std::string& value)
{
    std::ostringstream out;
    for (const unsigned char c : value)
    {
        switch (c)
        {
        case '"': out << "\\\""; break;
        case '\\': out << "\\\\"; break;
        case '\b': out << "\\b"; break;
        case '\f': out << "\\f"; break;
        case '\n': out << "\\n"; break;
        case '\r': out << "\\r"; break;
        case '\t': out << "\\t"; break;
        default:
            if (c < 0x20) out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<unsigned>(c) << std::dec;
            else out << static_cast<char>(c);
        }
    }
    return out.str();
}

double percent(const std::uint64_t value, const std::uint64_t total)
{ return total == 0 ? 0.0 : 100.0 * static_cast<double>(value) / static_cast<double>(total); }

std::string milliseconds(const std::uint64_t ns)
{ std::ostringstream out; out << std::fixed << std::setprecision(3) << static_cast<double>(ns) / 1'000'000.0; return out.str(); }
} // namespace

RuntimeProfiler::RuntimeProfiler(const Bytecode& bytecode)
    : functions_(bytecode.functions.size()), opcodes_(OpcodeSlots), opcodePairs_(PairSlots, 0)
{
    for (std::size_t i = 0; i < bytecode.functions.size(); ++i)
    {
        auto& profile = functions_[i];
        profile.functionId = static_cast<std::uint32_t>(i);
        const auto nameId = bytecode.functions[i].qualifiedName;
        if (nameId < bytecode.stringTable.size()) profile.name = bytecode.stringTable[nameId];
        else profile.name = "<function-" + std::to_string(i) + ">";
    }
    for (std::size_t i = 0; i < opcodes_.size(); ++i)
        opcodes_[i].opcode = static_cast<Opcode>(i);
}

std::uint64_t RuntimeProfiler::nowNanoseconds() noexcept
{
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

void RuntimeProfiler::beginExecution() noexcept
{ executionStartedAt_ = nowNanoseconds(); executionFinishedAt_ = 0; }

void RuntimeProfiler::endExecution() noexcept
{ executionFinishedAt_ = nowNanoseconds(); }

std::uint64_t RuntimeProfiler::beginFunction(const std::uint32_t functionId) noexcept
{
    if (functionId < functions_.size()) ++functions_[functionId].calls;
    return nowNanoseconds();
}

std::uint64_t RuntimeProfiler::finishFunction(const std::uint32_t functionId,
                                              const std::uint64_t startedAt,
                                              const std::uint64_t childNanoseconds) noexcept
{
    const auto now = nowNanoseconds();
    const auto inclusive = now >= startedAt ? now - startedAt : 0;
    if (functionId >= functions_.size()) return inclusive;
    auto& profile = functions_[functionId];
    profile.inclusiveNanoseconds += inclusive;
    profile.exclusiveNanoseconds += inclusive >= childNanoseconds ? inclusive - childNanoseconds : 0;
    if (inclusive < profile.minimumNanoseconds) profile.minimumNanoseconds = inclusive;
    profile.maximumNanoseconds = std::max(profile.maximumNanoseconds, inclusive);
    return inclusive;
}

void RuntimeProfiler::recordInstruction(const Opcode opcode, const std::uint64_t elapsedNanoseconds) noexcept
{
    const auto index = static_cast<std::size_t>(opcode);
    if (index >= opcodes_.size()) return;
    ++instructionCount_;
    auto& profile = opcodes_[index];
    ++profile.count;
    profile.totalNanoseconds += elapsedNanoseconds;
    if (previousOpcode_ != 0)
        ++opcodePairs_[static_cast<std::size_t>(previousOpcode_) * OpcodeSlots + index];
    previousOpcode_ = static_cast<std::uint8_t>(opcode);
}

void RuntimeProfiler::recordLoopBackEdge(const std::uint32_t functionId) noexcept
{ if (functionId < functions_.size()) ++functions_[functionId].loopBackEdges; }

ProfileReport RuntimeProfiler::snapshot(const MemoryStatistics& memory) const
{
    ProfileReport report;
    const auto now = executionFinishedAt_ != 0 ? executionFinishedAt_ : nowNanoseconds();
    report.totalRuntimeNanoseconds = executionStartedAt_ != 0 && now >= executionStartedAt_ ? now - executionStartedAt_ : 0;
    report.instructionCount = instructionCount_;
    report.memory = memory;
    std::ostringstream thread;
    thread << std::this_thread::get_id();
    report.threadId = thread.str();
    report.functions = functions_;
    for(auto& function:report.functions)if(function.calls==0)function.minimumNanoseconds=0;
    for (std::size_t i = 1; i < opcodes_.size(); ++i)
        if (opcodes_[i].count != 0) report.opcodes.push_back(opcodes_[i]);
    for (std::size_t first = 1; first < OpcodeSlots; ++first)
        for (std::size_t second = 1; second < OpcodeSlots; ++second)
        {
            const auto count = opcodePairs_[first * OpcodeSlots + second];
            if (count != 0) report.opcodePairs.push_back({static_cast<Opcode>(first), static_cast<Opcode>(second), count});
        }
    return report;
}

std::string formatProfileReport(const ProfileReport& report,const ProfileDisplayOptions options)
{
    std::ostringstream out;
    out << "WobbleScript Runtime Profile\n============================\n"
        << "Total runtime: " << milliseconds(report.totalRuntimeNanoseconds) << " ms\n"
        << "Executed instructions: " << report.instructionCount << "\n";
    if(options.threads)out << "Execution thread: " << report.threadId << "\n";

    if(options.functions)
    {
        auto functions = report.functions;
        std::sort(functions.begin(), functions.end(), [](const auto& a, const auto& b) { return a.inclusiveNanoseconds > b.inclusiveNanoseconds; });
        out << "\nFunctions by inclusive time\n"
            << "Function | Calls | Inclusive ms | Exclusive ms | Avg ms | Min ms | Max ms | Runtime % | Loop edges\n";
        for (const auto& f : functions)
        {
            if (f.calls == 0) continue;
            out << f.name << " | " << f.calls << " | " << milliseconds(f.inclusiveNanoseconds)
                << " | " << milliseconds(f.exclusiveNanoseconds) << " | "
                << milliseconds(f.inclusiveNanoseconds / f.calls) << " | " << milliseconds(f.minimumNanoseconds)
                << " | " << milliseconds(f.maximumNanoseconds) << " | " << std::fixed << std::setprecision(1)
                << percent(f.exclusiveNanoseconds, report.totalRuntimeNanoseconds) << "% | " << f.loopBackEdges << '\n';
        }
        std::sort(functions.begin(),functions.end(),[](const auto& a,const auto& b){return a.calls>b.calls;});
        out << "\nFunctions by call count\nFunction | Calls | Avg inclusive ms\n";
        for(std::size_t i=0;i<std::min<std::size_t>(10,functions.size());++i)
            if(functions[i].calls!=0)
                out<<functions[i].name<<" | "<<functions[i].calls<<" | "
                   <<milliseconds(functions[i].inclusiveNanoseconds/functions[i].calls)<<'\n';
    }

    if(options.opcodes)
    {
        auto opcodes = report.opcodes;
        std::sort(opcodes.begin(), opcodes.end(), [](const auto& a, const auto& b)
        { return a.totalNanoseconds == b.totalNanoseconds ? a.count > b.count : a.totalNanoseconds > b.totalNanoseconds; });
        out << "\nOpcodes by measured time\nOpcode | Count | Frequency % | Total ms | Avg ns\n";
        for (const auto& op : opcodes)
            out << opcodeName(op.opcode) << " | " << op.count << " | " << std::fixed << std::setprecision(2)
                << percent(op.count, report.instructionCount) << "% | " << milliseconds(op.totalNanoseconds)
                << " | " << (op.count ? op.totalNanoseconds / op.count : 0) << '\n';
        std::sort(opcodes.begin(),opcodes.end(),[](const auto& a,const auto& b){return a.count>b.count;});
        out << "\nMost frequently executed opcodes\nOpcode | Count | Frequency %\n";
        for(std::size_t i=0;i<std::min<std::size_t>(10,opcodes.size());++i)
            out<<opcodeName(opcodes[i].opcode)<<" | "<<opcodes[i].count<<" | "
               <<std::fixed<<std::setprecision(2)<<percent(opcodes[i].count,report.instructionCount)<<"%\n";
        std::sort(opcodes.begin(),opcodes.end(),[](const auto& a,const auto& b)
        {return a.totalNanoseconds==b.totalNanoseconds?a.count>b.count:a.totalNanoseconds>b.totalNanoseconds;});

        auto pairs = report.opcodePairs;
        std::sort(pairs.begin(), pairs.end(), [](const auto& a, const auto& b) { return a.count > b.count; });
        out << "\nMost common consecutive opcode pairs\nPair | Count\n";
        for (std::size_t i = 0; i < std::min<std::size_t>(10, pairs.size()); ++i)
            out << opcodeName(pairs[i].first) << " -> " << opcodeName(pairs[i].second) << " | " << pairs[i].count << '\n';
        out << "\nPotential optimization targets\n";
        if(!opcodes.empty())
            out << "- Highest measured opcode cost: " << opcodeName(opcodes.front().opcode)
                << " (" << milliseconds(opcodes.front().totalNanoseconds) << " ms total)\n";
        if(!pairs.empty())
            out << "- Most repeated sequence: " << opcodeName(pairs.front().first) << " -> "
                << opcodeName(pairs.front().second) << " (" << pairs.front().count << " occurrences)\n";
        const auto loop=std::max_element(report.functions.begin(),report.functions.end(),
            [](const auto& a,const auto& b){return a.loopBackEdges<b.loopBackEdges;});
        if(loop!=report.functions.end()&&loop->loopBackEdges!=0)
            out << "- Loop hotspot: " << loop->name << " (" << loop->loopBackEdges << " backward branches)\n";
    }

    if(options.memory)
    {
        const auto& m = report.memory;
        out << "\nMemory\nCurrent allocated: " << m.allocatedBytes() << " bytes\n"
            << "Peak allocated: " << m.peakMemoryBytes << " bytes\n"
            << "Active allocations: " << m.activeAllocations << "\n"
            << "Total allocations: " << m.totalAllocationCount << "\n"
            << "Allocation frequency: " << std::fixed << std::setprecision(2)
            << (report.totalRuntimeNanoseconds == 0 ? 0.0 : static_cast<double>(m.totalAllocationCount) * 1'000'000'000.0 / report.totalRuntimeNanoseconds)
            << " allocations/s\n"
            << "Managed bytes: " << m.managedAllocatedBytes << " | Manual bytes: " << m.manualAllocatedBytes << '\n';
    }
    return out.str();
}

std::string profileReportJson(const ProfileReport& report)
{
    std::ostringstream out;
    out << "{\n  \"schemaVersion\": " << report.schemaVersion
        << ",\n  \"totalRuntimeNanoseconds\": " << report.totalRuntimeNanoseconds
        << ",\n  \"instructionCount\": " << report.instructionCount
        << ",\n  \"threadId\": \"" << jsonEscape(report.threadId) << "\",\n  \"functions\": [";
    for (std::size_t i = 0; i < report.functions.size(); ++i)
    {
        const auto& f = report.functions[i];
        out << (i ? "," : "") << "\n    {\"id\": " << f.functionId << ", \"name\": \"" << jsonEscape(f.name)
            << "\", \"calls\": " << f.calls << ", \"inclusiveNanoseconds\": " << f.inclusiveNanoseconds
            << ", \"exclusiveNanoseconds\": " << f.exclusiveNanoseconds << ", \"averageNanoseconds\": "
            << (f.calls ? f.inclusiveNanoseconds / f.calls : 0) << ", \"minimumNanoseconds\": " << f.minimumNanoseconds
            << ", \"maximumNanoseconds\": " << f.maximumNanoseconds << ", \"runtimePercentExclusive\": "
            << percent(f.exclusiveNanoseconds, report.totalRuntimeNanoseconds) << ", \"loopBackEdges\": " << f.loopBackEdges << "}";
    }
    out << "\n  ],\n  \"opcodes\": [";
    for (std::size_t i = 0; i < report.opcodes.size(); ++i)
    {
        const auto& op = report.opcodes[i];
        out << (i ? "," : "") << "\n    {\"name\": \"" << opcodeName(op.opcode) << "\", \"count\": " << op.count
            << ", \"totalNanoseconds\": " << op.totalNanoseconds << ", \"frequencyPercent\": "
            << percent(op.count, report.instructionCount) << "}";
    }
    out << "\n  ],\n  \"opcodePairs\": [";
    for (std::size_t i = 0; i < report.opcodePairs.size(); ++i)
    {
        const auto& p = report.opcodePairs[i];
        out << (i ? "," : "") << "\n    {\"first\": \"" << opcodeName(p.first) << "\", \"second\": \""
            << opcodeName(p.second) << "\", \"count\": " << p.count << "}";
    }
    const auto& m = report.memory;
    out << "\n  ],\n  \"memory\": {\"currentBytes\": " << m.allocatedBytes()
        << ", \"peakBytes\": " << m.peakMemoryBytes << ", \"manualBytes\": " << m.manualAllocatedBytes
        << ", \"managedBytes\": " << m.managedAllocatedBytes << ", \"activeAllocations\": " << m.activeAllocations
        << ", \"totalAllocations\": " << m.totalAllocationCount << ", \"totalDeallocations\": " << m.totalDeallocationCount
        << ", \"garbageCollections\": " << m.collectionCount << "}\n}\n";
    return out.str();
}
} // namespace wobble
