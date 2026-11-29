#include "Bytecode/BytecodeGenerator.hpp"
#include "Lexer/Lexer.hpp"
#include "Parser/Parser.hpp"
#include "Semantic/SemanticAnalyzer.hpp"
#include "VM/Concurrency/ExecutionScheduler.hpp"
#include "VM/VM.hpp"

#include <chrono>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
using Clock = std::chrono::steady_clock;
std::shared_ptr<const wobble::Bytecode> compile(const std::string& source)
{
    wobble::Lexer lexer(source, "concurrency-benchmark.wbs");
    wobble::Parser parser(lexer.tokenize());
    auto parsed = parser.parse();
    if (!parsed.successful()) throw std::runtime_error("benchmark source did not parse");
    wobble::SemanticAnalyzer analyzer;
    auto semantic = analyzer.analyze(*parsed.program);
    if (!semantic.successful()) throw std::runtime_error("benchmark source failed semantic analysis");
    wobble::BytecodeGenerator generator;
    return std::make_shared<const wobble::Bytecode>(generator.generate(*parsed.program, semantic, "concurrency-benchmark.wbs"));
}

double milliseconds(const Clock::duration duration)
{ return std::chrono::duration<double, std::milli>(duration).count(); }

std::vector<wobble::MemoryStatistics> runSequential(const std::shared_ptr<const wobble::Bytecode>& bytecode,
                                                    const std::size_t count)
{
    std::vector<wobble::MemoryStatistics> memory;
    memory.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        std::istringstream input;
        std::ostringstream output;
        wobble::VirtualMachine vm(bytecode, input, output);
        static_cast<void>(vm.run());
        memory.push_back(vm.memoryStatistics());
    }
    return memory;
}

std::size_t averagePeakBytes(const std::vector<wobble::MemoryStatistics>& values)
{
    std::size_t total = 0;
    for (const auto& value : values) total += value.peakMemoryBytes;
    return values.empty() ? 0 : total / values.size();
}

void benchmark(const std::string& label, const std::shared_ptr<const wobble::Bytecode>& bytecode)
{
    constexpr std::size_t Contexts = 4;
    const auto sequentialStart = Clock::now();
    const auto sequentialMemory = runSequential(bytecode, Contexts);
    const double sequentialMs = milliseconds(Clock::now() - sequentialStart);
    std::cout << label << " (" << Contexts << " VM contexts)\n"
              << "  sequential: " << sequentialMs << " ms (mean VM peak "
              << averagePeakBytes(sequentialMemory) << " bytes)\n";

    for (const std::size_t workers : {1U, 2U, 4U})
    {
        const auto constructionStart = Clock::now();
        wobble::ExecutionScheduler scheduler({workers, workers, wobble::ShutdownPolicy::Drain});
        const double startupMs = milliseconds(Clock::now() - constructionStart);
        const auto parallelStart = Clock::now();
        std::vector<wobble::ExecutionHandle> tasks;
        tasks.reserve(Contexts);
        for (std::size_t i = 0; i < Contexts; ++i) tasks.push_back(scheduler.submitProgram(bytecode));
        for (const auto& task : tasks) static_cast<void>(task.get());
        const double parallelMs = milliseconds(Clock::now() - parallelStart);
        const double throughput = static_cast<double>(Contexts) * 1000.0 / parallelMs;
        std::vector<wobble::MemoryStatistics> parallelMemory;
        parallelMemory.reserve(tasks.size());
        for (const auto& task : tasks) parallelMemory.push_back(task.memoryStatistics());
        std::cout << "  " << workers << " worker(s): " << parallelMs << " ms"
                  << " (" << throughput << " contexts/s, pool startup " << startupMs
                  << " ms, mean VM peak " << averagePeakBytes(parallelMemory)
                  << " bytes, speedup " << sequentialMs / parallelMs << "x)\n";
        scheduler.shutdown();
    }
}
} // namespace

int main()
{
    try
    {
        const auto cpuSmall = compile(R"(
namespace Main { class Program { void Main() {
    int i = 0; int sum = 0;
    while (i < 1000) { sum += i; i++; }
    print(sum);
} } }
)");
        const auto cpuLarge = compile(R"(
namespace Main { class Program { void Main() {
    int i = 0; int sum = 0;
    while (i < 150000) { sum += i; i++; }
    print(sum);
} } }
)");
        const auto memorySmall = compile(R"(
using Mm;
namespace Main { class Node { public int value = 7; } class Program { void Main() {
    int i = 0;
    while (i < 250) { Node node = new Node(); i++; }
    Mm.collect(); print(Mm.getObjectCount());
} } }
)");
        const auto memoryLarge = compile(R"(
using Mm;
namespace Main { class Node { public int value = 7; } class Program { void Main() {
    int i = 0;
    while (i < 5000) { Node node = new Node(); i++; }
    Mm.collect(); print(Mm.getObjectCount());
} } }
)");

        const auto logicalCpus = wobble::ExecutionScheduler::logicalCpuCount();
        std::cout << "WobbleScript multicore VM benchmark\n"
                  << "Logical CPUs reported: " << (logicalCpus == 0 ? 1 : logicalCpus) << "\n"
                  << "Four independent VMs share immutable bytecode; timing includes dispatch and VM startup.\n";
        benchmark("Small CPU loop (1,000 iterations)", cpuSmall);
        benchmark("Large CPU loop (150,000 iterations)", cpuLarge);
        benchmark("Small managed allocation loop (250 objects)", memorySmall);
        benchmark("Large managed allocation loop (5,000 objects)", memoryLarge);
    }
    catch (const std::exception& error)
    {
        std::cerr << "Concurrency benchmark failed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
