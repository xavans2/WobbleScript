#pragma once

#include "../RuntimeError.hpp"
#include "../RuntimeValue.hpp"
#include "../Memory/Allocation.hpp"
#include "Cancellation.hpp"
#include "../../Compiler/Bytecode/Bytecode.hpp"

#include <atomic>
#include <cstddef>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <ostream>
#include <queue>
#include <string>
#include <thread>
#include <vector>

namespace wobble
{
struct VMOptions;
class DebuggerController;

enum class ExecutionStatus : std::uint8_t { Queued, Running, Completed, Cancelled, Failed };
enum class ShutdownPolicy : std::uint8_t { Drain, CancelPending };

struct SchedulerOptions
{
    // Zero selects min(hardware_concurrency, maximumWorkerCount), with one as
    // the fallback when the platform cannot report its CPU count.
    std::size_t workerCount = 0;
    std::size_t maximumWorkerCount = 64;
    ShutdownPolicy shutdownPolicy = ShutdownPolicy::CancelPending;
    std::size_t maximumQueuedContexts = 4096;
};

struct SchedulerStatistics
{
    std::size_t logicalCpuCount = 0;
    std::size_t activeWorkerCount = 0;
    std::size_t queuedContextCount = 0;
    std::size_t runningContextCount = 0;
    std::uint64_t submittedContextCount = 0;
    std::uint64_t completedContextCount = 0;
    std::uint64_t cancelledContextCount = 0;
    std::uint64_t failedContextCount = 0;
};

struct ExecutionContextState;

class ExecutionHandle final
{
public:
    ExecutionHandle() = default;
    [[nodiscard]] explicit operator bool() const noexcept { return static_cast<bool>(state_); }
    [[nodiscard]] std::uint64_t id() const noexcept;
    [[nodiscard]] ExecutionStatus status() const noexcept;
    [[nodiscard]] std::thread::id workerThreadId() const;
    [[nodiscard]] std::string errorMessage() const;
    [[nodiscard]] std::string output() const;
    [[nodiscard]] MemoryStatistics memoryStatistics() const;
    void cancel() const noexcept;
    void wait() const;
    [[nodiscard]] RuntimeValue get() const;

private:
    explicit ExecutionHandle(std::shared_ptr<ExecutionContextState> state) : state_(std::move(state)) {}
    std::shared_ptr<ExecutionContextState> state_;
    friend class ExecutionScheduler;
};

class ExecutionScheduler final
{
public:
    using Work = std::function<RuntimeValue(CancellationToken, std::uint64_t,
                                            std::ostream&, MemoryStatistics&)>;

    explicit ExecutionScheduler(SchedulerOptions options = {});
    ~ExecutionScheduler();
    ExecutionScheduler(const ExecutionScheduler&) = delete;
    ExecutionScheduler& operator=(const ExecutionScheduler&) = delete;

    [[nodiscard]] ExecutionHandle submit(Work work);
    [[nodiscard]] ExecutionHandle submitProgram(std::shared_ptr<const Bytecode> bytecode,
                                                std::string input = {});
    [[nodiscard]] ExecutionHandle submitProgram(std::shared_ptr<const Bytecode> bytecode,
                                                std::string input, const VMOptions& options);
    [[nodiscard]] ExecutionHandle submitProgram(std::shared_ptr<const Bytecode> bytecode,
                                                std::string input, const VMOptions& options,
                                                std::shared_ptr<DebuggerController> debugger);
    [[nodiscard]] SchedulerStatistics statistics() const;
    [[nodiscard]] static std::size_t logicalCpuCount() noexcept;
    [[nodiscard]] static std::size_t recommendedWorkerCount(std::size_t maximum = 64) noexcept;
    void shutdown();

private:
    void workerLoop();

    SchedulerOptions options_;
    std::mutex shutdownMutex_;
    mutable std::mutex mutex_;
    std::condition_variable condition_;
    std::queue<std::shared_ptr<ExecutionContextState>> queue_;
    std::vector<std::thread> workers_;
    std::vector<std::weak_ptr<ExecutionContextState>> contexts_;
    std::uint64_t nextContextId_ = 1;
    std::uint64_t submitted_ = 0;
    std::uint64_t completed_ = 0;
    std::uint64_t cancelled_ = 0;
    std::uint64_t failed_ = 0;
    std::size_t running_ = 0;
    bool accepting_ = true;
    bool stopping_ = false;
};
} // namespace wobble
