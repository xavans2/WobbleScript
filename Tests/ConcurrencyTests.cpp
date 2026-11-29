#include "Bytecode/BytecodeGenerator.hpp"
#include "Lexer/Lexer.hpp"
#include "Parser/Parser.hpp"
#include "Semantic/SemanticAnalyzer.hpp"
#include "VM/Concurrency/ExecutionScheduler.hpp"
#include "VM/Debugger/Debugger.hpp"
#include "VM/VM.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

namespace
{
using namespace std::chrono_literals;

void require(const bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

std::shared_ptr<const wobble::Bytecode> compile(const std::string& source)
{
    wobble::Lexer lexer(source, "concurrency-test.wbs");
    wobble::Parser parser(lexer.tokenize());
    auto parsed = parser.parse();
    if (!parsed.successful()) throw std::runtime_error("concurrency source did not parse");
    wobble::SemanticAnalyzer analyzer;
    auto semantic = analyzer.analyze(*parsed.program);
    if (!semantic.successful()) throw std::runtime_error("concurrency source did not pass semantic analysis");
    wobble::BytecodeGenerator generator;
    return std::make_shared<const wobble::Bytecode>(generator.generate(*parsed.program, semantic, "concurrency-test.wbs"));
}

bool waitFor(const std::function<bool()>& predicate)
{
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (predicate()) return true;
        std::this_thread::yield();
    }
    return predicate();
}

void testCpuDetectionAndConfiguration()
{
    const auto detected = wobble::ExecutionScheduler::logicalCpuCount();
    require(detected == 0 || detected < 1'000'000, "logical CPU detection returned an invalid count");
    require(wobble::ExecutionScheduler::recommendedWorkerCount(4) >= 1,
            "scheduler must choose one worker when hardware concurrency is unavailable");
    require(wobble::ExecutionScheduler::recommendedWorkerCount(4) <= 4,
            "recommended worker count exceeded its configured cap");

    wobble::ExecutionScheduler single({1, 1, wobble::ShutdownPolicy::Drain});
    auto task = single.submit([](wobble::CancellationToken, std::uint64_t, std::ostream&, wobble::MemoryStatistics&) { return wobble::RuntimeValue(std::int64_t{7}); });
    require(std::get<std::int64_t>(task.get().storage()) == 7, "single-worker scheduler did not run a task");
    require(single.statistics().activeWorkerCount == 1, "single-core worker configuration was not respected");
}

void testActualWorkerOverlap()
{
    wobble::ExecutionScheduler scheduler({2, 2, wobble::ShutdownPolicy::Drain});
    std::atomic<int> active{0};
    std::atomic<int> peak{0};
    std::atomic<int> started{0};
    const auto work = [&](wobble::CancellationToken, const std::uint64_t id, std::ostream&, wobble::MemoryStatistics&)
    {
        const int nowActive = active.fetch_add(1, std::memory_order_acq_rel) + 1;
        int observed = peak.load(std::memory_order_relaxed);
        while (observed < nowActive && !peak.compare_exchange_weak(observed, nowActive,
                    std::memory_order_release, std::memory_order_relaxed)) {}
        started.fetch_add(1, std::memory_order_release);
        const auto deadline = std::chrono::steady_clock::now() + 2s;
        while (started.load(std::memory_order_acquire) < 2 && std::chrono::steady_clock::now() < deadline)
            std::this_thread::yield();
        active.fetch_sub(1, std::memory_order_acq_rel);
        return wobble::RuntimeValue(static_cast<std::int64_t>(id));
    };

    auto first = scheduler.submit(work);
    auto second = scheduler.submit(work);
    static_cast<void>(first.get());
    static_cast<void>(second.get());
    require(peak.load(std::memory_order_acquire) == 2, "scheduler did not run two tasks at the same time");
}

void testConcurrentBytecodeAndIsolatedState()
{
    const auto program = compile(R"(
namespace Main {
    int counter = 0;
    class Program {
        void Main() {
            int i = 0;
            while (i < 500) { counter += 1; i++; }
            print(counter);
        }
    }
}
)");
    wobble::ExecutionScheduler scheduler({4, 4, wobble::ShutdownPolicy::Drain});
    std::vector<wobble::ExecutionHandle> tasks;
    for (int i = 0; i < 12; ++i) tasks.push_back(scheduler.submitProgram(program));
    for (const auto& task : tasks)
    {
        require(task.get().isNull(), "void WobbleScript entry returned an unexpected value");
        require(task.status() == wobble::ExecutionStatus::Completed, "bytecode context did not complete");
        require(task.id() != 0, "scheduled bytecode context has no identifier");
        require(task.workerThreadId() != std::thread::id{}, "scheduled bytecode context has no worker thread ID");
        require(task.errorMessage().empty(), "successful bytecode execution retained an error");
        require(task.output() == "500\n", "concurrent context output was lost or mixed with another VM");
    }
    require(std::all_of(tasks.begin(), tasks.end(), [](const auto& task) { return task.id() != 0; }),
            "scheduler returned an invalid execution context");

    const auto stats = scheduler.statistics();
    require(stats.submittedContextCount == 12 && stats.completedContextCount == 12,
            "scheduler completion statistics did not match submitted bytecode contexts");
    require(stats.runningContextCount == 0 && stats.queuedContextCount == 0,
            "scheduler retained active or queued work after all contexts completed");
}

void testFailureIsolationAndContextDiagnostics()
{
    const auto failing = compile(R"(
namespace Main { class Program { void Main() { int zero = 1 / 0; print(zero); } } }
)");
    const auto healthy = compile(R"(
namespace Main { class Program { void Main() { print("still running"); } } }
)");
    wobble::ExecutionScheduler scheduler({2, 2, wobble::ShutdownPolicy::Drain});
    const auto brokenTask = scheduler.submitProgram(failing);
    const auto healthyTask = scheduler.submitProgram(healthy);
    bool threw = false;
    try { static_cast<void>(brokenTask.get()); }
    catch (const wobble::RuntimeError&) { threw = true; }
    require(threw, "runtime failure in a worker context was not propagated");
    require(brokenTask.status() == wobble::ExecutionStatus::Failed, "failed context has the wrong status");
    const auto contextualError = brokenTask.errorMessage();
    const auto contextLabel = "Execution context: " + std::to_string(brokenTask.id());
    require(contextualError.find(contextLabel) != std::string::npos,
            "failure diagnostics do not identify their execution context");
    require(contextualError.find(contextLabel, contextualError.find(contextLabel) + contextLabel.size()) == std::string::npos,
            "failure diagnostics repeated their execution context identity");
    require(healthyTask.get().isNull(), "one context failure disrupted an unrelated VM context");
    require(healthyTask.status() == wobble::ExecutionStatus::Completed,
            "healthy context did not finish after a sibling failure");
    require(healthyTask.errorMessage().empty(), "healthy context inherited a sibling failure");
    require(healthyTask.output() == "still running\n", "successful context output was not captured");
}

void testDebuggerContextIdentity()
{
    const auto program = compile(R"(
namespace Main { class Program { void Main() { print("debug context"); } } }
)");
    auto debugger = std::make_shared<wobble::DebuggerController>();
    wobble::DebugSnapshot observed;
    debugger->setPauseHandler([&](const wobble::DebugSnapshot& snapshot)
    {
        observed = snapshot;
        return wobble::DebugAction::Stop;
    });
    debugger->requestPause();
    wobble::ExecutionScheduler scheduler({1, 1, wobble::ShutdownPolicy::Drain});
    auto task = scheduler.submitProgram(program, {}, wobble::VMOptions{}, debugger);
    static_cast<void>(task.get());
    require(observed.executionContextId == task.id(), "debugger snapshot omitted its execution context ID");
    require(!observed.workerThreadId.empty(), "debugger snapshot omitted its worker thread ID");
}

void testCancellationAndShutdown()
{
    wobble::ExecutionScheduler scheduler({1, 1, wobble::ShutdownPolicy::CancelPending, 1});
    std::atomic<bool> entered{false};
    auto active = scheduler.submit([&](const wobble::CancellationToken token, std::uint64_t, std::ostream&, wobble::MemoryStatistics&)
    {
        entered.store(true, std::memory_order_release);
        while (!token.stop_requested()) std::this_thread::yield();
        throw wobble::RuntimeError("cooperative cancellation observed");
        return wobble::RuntimeValue{};
    });
    require(waitFor([&] { return entered.load(std::memory_order_acquire); }), "cancellable work never started");
    auto pending = scheduler.submit([](wobble::CancellationToken, std::uint64_t, std::ostream&, wobble::MemoryStatistics&)
    { return wobble::RuntimeValue(std::int64_t{99}); });
    bool queueBounded = false;
    try { static_cast<void>(scheduler.submit([](wobble::CancellationToken, std::uint64_t, std::ostream&, wobble::MemoryStatistics&) { return wobble::RuntimeValue{}; })); }
    catch (const wobble::RuntimeError&) { queueBounded = true; }
    require(queueBounded, "scheduler queue exceeded its configured capacity");
    scheduler.shutdown();
    require(active.status() == wobble::ExecutionStatus::Cancelled,
            "running context did not stop cooperatively during scheduler shutdown");
    require(pending.status() == wobble::ExecutionStatus::Cancelled,
            "queued context was not cancelled during scheduler shutdown");
    require(!scheduler.statistics().activeWorkerCount, "workers remained after scheduler shutdown");
    bool rejectsNewWork = false;
    try { static_cast<void>(scheduler.submit([](wobble::CancellationToken, std::uint64_t, std::ostream&, wobble::MemoryStatistics&) { return wobble::RuntimeValue{}; })); }
    catch (const wobble::RuntimeError&) { rejectsNewWork = true; }
    require(rejectsNewWork, "shut-down scheduler accepted new work");
}

void testManagedMemoryAndCancellationInsideVm()
{
    const auto managed = compile(R"(
using Mm;
namespace Main { class Node { public int value = 3; } class Program { void Main() {
    int i = 0;
    while (i < 96) { Node node = new Node(); i++; }
    Mm.collect(); print(Mm.getObjectCount());
} } }
)");
    wobble::ExecutionScheduler scheduler({3, 3, wobble::ShutdownPolicy::Drain});
    std::vector<wobble::ExecutionHandle> tasks;
    for (int i = 0; i < 9; ++i) tasks.push_back(scheduler.submitProgram(managed));
    for (const auto& task : tasks)
    {
        static_cast<void>(task.get());
        require(task.status() == wobble::ExecutionStatus::Completed,
                "context-local managed heap failed under concurrent execution");
        const auto memory = task.memoryStatistics();
        require(memory.totalAllocationCount >= 96 && memory.peakMemoryBytes > 0,
                "scheduled VM did not retain its per-context memory statistics");
        const auto liveObjects = std::stoi(task.output());
        require(liveObjects > 0 && liveObjects < 96,
                "managed collection did not preserve live locals while reclaiming unreachable objects");
    }

    const auto longProgram = compile(R"(
namespace Main { class Program { void Main() { int i = 0; while (i < 100000000) { i++; } } } }
)");
    auto cancelledVm = scheduler.submitProgram(longProgram);
    require(waitFor([&] { return cancelledVm.status() == wobble::ExecutionStatus::Running; }),
            "long-running VM never entered execution");
    cancelledVm.cancel();
    bool cancellationPropagated = false;
    try { static_cast<void>(cancelledVm.get()); }
    catch (const wobble::RuntimeError& error)
    { cancellationPropagated = std::string(error.what()).find("cancel") != std::string::npos; }
    require(cancellationPropagated, "VM instruction loop did not observe cooperative cancellation");
    require(cancelledVm.status() == wobble::ExecutionStatus::Cancelled,
            "cancelled bytecode context has the wrong status");
}

void testSchedulerProfilerIntegration()
{
    const auto program=compile("namespace Main { class Program { void Main() { int i = 0; while (i < 100) { i++; } print(i); } } }");
    wobble::ExecutionScheduler scheduler({2,2,wobble::ShutdownPolicy::Drain});
    wobble::VMOptions options;options.enableProfiler=true;
    auto first=scheduler.submitProgram(program,{},options);
    auto second=scheduler.submitProgram(program,{},options);
    static_cast<void>(first.get());static_cast<void>(second.get());
    for(const auto* task:{&first,&second})
    {
        const auto report=task->profilerReport();
        require(report.has_value()&&report->instructionCount>0,
                "scheduler handle did not expose its VM thread-local profile");
        require(!report->threadId.empty(),"worker VM profile did not identify its execution thread");
        require(task->queueWaitNanoseconds()>0&&task->taskDurationNanoseconds()>0,
                "execution handle did not report per-task queue wait and execution duration");
    }
    const auto stats=scheduler.statistics();
    std::uint64_t starts=0,completions=0,busy=0,idle=0;
    for(const auto& worker:stats.workers)
    {starts+=worker.tasksStarted;completions+=worker.tasksCompleted;busy+=worker.busyNanoseconds;idle+=worker.idleNanoseconds;}
    require(starts==2&&completions==2&&busy>0,
            "scheduler did not report per-worker task and busy-time statistics");
    require(stats.totalTaskNanoseconds==busy&&stats.totalWorkerIdleNanoseconds==idle,
            "scheduler aggregate thread timing did not match worker totals");
    for(const auto& worker:stats.workers)
        require(worker.utilizationPercent>=0.0&&worker.utilizationPercent<=100.0,
                "scheduler reported invalid worker utilization");
}
} // namespace

int main()
{
    try
    {
        testCpuDetectionAndConfiguration();
        testActualWorkerOverlap();
        testConcurrentBytecodeAndIsolatedState();
        testFailureIsolationAndContextDiagnostics();
        testDebuggerContextIdentity();
        testCancellationAndShutdown();
        testManagedMemoryAndCancellationInsideVm();
        testSchedulerProfilerIntegration();
        std::cout << "All concurrency tests passed.\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << "Concurrency test failure: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
