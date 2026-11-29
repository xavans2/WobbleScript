#include "ExecutionScheduler.hpp"

#include "../VM.hpp"

#include <algorithm>
#include <chrono>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace wobble
{
struct ProfileReportStorage
{
    mutable std::mutex mutex;
    std::optional<ProfileReport> report;
};

struct ExecutionContextState
{
    explicit ExecutionContextState(const std::uint64_t value, ExecutionScheduler::Work workItem)
        : contextId(value), work(std::move(workItem)), result(completion.get_future().share()) {}

    std::uint64_t contextId;
    std::chrono::steady_clock::time_point enqueuedAt = std::chrono::steady_clock::now();
    ExecutionScheduler::Work work;
    CancellationSource cancellation;
    std::promise<RuntimeValue> completion;
    std::shared_future<RuntimeValue> result;
    std::atomic<ExecutionStatus> executionStatus{ExecutionStatus::Queued};
    mutable std::mutex mutex;
    std::thread::id threadId;
    std::string failure;
    std::string capturedOutput;
    MemoryStatistics memory;
    std::shared_ptr<ProfileReportStorage> profile;
    std::atomic<std::uint64_t> queueWaitNanoseconds{0};
    std::atomic<std::uint64_t> taskDurationNanoseconds{0};
};

namespace
{
std::string contextFailure(const std::uint64_t id, const std::thread::id thread,
                           const std::string& message)
{
    if (message.find("Execution context: " + std::to_string(id)) != std::string::npos)
        return message;
    std::ostringstream output;
    output << message << "\nExecution context: " << id << "\nWorker thread: " << thread;
    return output.str();
}

std::exception_ptr cancellationException()
{
    return std::make_exception_ptr(RuntimeError("Execution context cancelled."));
}
} // namespace

std::uint64_t ExecutionHandle::id() const noexcept
{ return state_ ? state_->contextId : 0; }

ExecutionStatus ExecutionHandle::status() const noexcept
{ return state_ ? state_->executionStatus.load(std::memory_order_acquire) : ExecutionStatus::Failed; }

std::thread::id ExecutionHandle::workerThreadId() const
{
    if (!state_) return {};
    std::lock_guard lock(state_->mutex);
    return state_->threadId;
}

std::string ExecutionHandle::errorMessage() const
{
    if (!state_) return "Invalid execution handle.";
    std::lock_guard lock(state_->mutex);
    return state_->failure;
}

std::string ExecutionHandle::output() const
{
    if (!state_) return {};
    std::lock_guard lock(state_->mutex);
    return state_->capturedOutput;
}

MemoryStatistics ExecutionHandle::memoryStatistics() const
{
    if (!state_) return {};
    std::lock_guard lock(state_->mutex);
    return state_->memory;
}

std::optional<ProfileReport> ExecutionHandle::profilerReport() const
{
    if(!state_||!state_->profile)return std::nullopt;
    std::lock_guard lock(state_->profile->mutex);
    return state_->profile->report;
}

std::uint64_t ExecutionHandle::queueWaitNanoseconds() const noexcept
{return state_?state_->queueWaitNanoseconds.load(std::memory_order_acquire):0;}

std::uint64_t ExecutionHandle::taskDurationNanoseconds() const noexcept
{return state_?state_->taskDurationNanoseconds.load(std::memory_order_acquire):0;}

void ExecutionHandle::cancel() const noexcept
{ if (state_) state_->cancellation.request_stop(); }

void ExecutionHandle::wait() const
{ if (state_) state_->result.wait(); }

RuntimeValue ExecutionHandle::get() const
{
    if (!state_) throw RuntimeError("Cannot join an invalid execution handle.");
    return state_->result.get();
}

ExecutionScheduler::ExecutionScheduler(SchedulerOptions options) : options_(options)
{
    if (options_.maximumWorkerCount == 0)
        throw std::invalid_argument("Scheduler maximum worker count must be greater than zero.");
    if (options_.maximumQueuedContexts == 0)
        throw std::invalid_argument("Scheduler maximum queued context count must be greater than zero.");
    const auto selected = options_.workerCount == 0
        ? recommendedWorkerCount(options_.maximumWorkerCount)
        : options_.workerCount;
    if (selected == 0 || selected > options_.maximumWorkerCount)
        throw std::invalid_argument("Scheduler worker count is outside the configured range.");
    options_.workerCount = selected;
    workerStatistics_.resize(options_.workerCount);
    for(std::size_t index=0;index<workerStatistics_.size();++index)workerStatistics_[index].index=index;
    workers_.reserve(options_.workerCount);
    try
    {
        for (std::size_t index = 0; index < options_.workerCount; ++index)
            workers_.emplace_back([this,index=workers_.size()] { workerLoop(index); });
    }
    catch (...)
    {
        {
            std::lock_guard lock(mutex_);
            accepting_ = false;
            stopping_ = true;
        }
        condition_.notify_all();
        for (auto& worker : workers_) if (worker.joinable()) worker.join();
        throw;
    }
}

ExecutionScheduler::~ExecutionScheduler()
{ shutdown(); }

ExecutionHandle ExecutionScheduler::submit(Work work)
{
    if (!work) throw std::invalid_argument("Cannot submit an empty execution task.");
    const auto lockStarted=std::chrono::steady_clock::now();
    std::lock_guard lock(mutex_);
    totalSchedulerLockWaitNanoseconds_+=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now()-lockStarted).count());
    if (!accepting_) throw RuntimeError("Execution scheduler is shutting down and no longer accepts work.");
    if (queue_.size() >= options_.maximumQueuedContexts)
        throw RuntimeError("Execution scheduler queue capacity has been reached.");
    contexts_.erase(std::remove_if(contexts_.begin(), contexts_.end(),
        [](const auto& context) { return context.expired(); }), contexts_.end());
    auto context = std::make_shared<ExecutionContextState>(nextContextId_++, std::move(work));
    queue_.push(context);
    contexts_.push_back(context);
    ++submitted_;
    condition_.notify_one();
    return ExecutionHandle(std::move(context));
}

ExecutionHandle ExecutionScheduler::submitProgram(std::shared_ptr<const Bytecode> bytecode,
                                                   std::string input)
{ return submitProgram(std::move(bytecode), std::move(input), VMOptions{}); }

ExecutionHandle ExecutionScheduler::submitProgram(std::shared_ptr<const Bytecode> bytecode,
                                                   std::string input, const VMOptions& requestedOptions)
{ return submitProgram(std::move(bytecode), std::move(input), requestedOptions, {}); }

ExecutionHandle ExecutionScheduler::submitProgram(std::shared_ptr<const Bytecode> bytecode,
                                                   std::string input, const VMOptions& requestedOptions,
                                                   std::shared_ptr<DebuggerController> debugger)
{
    if (!bytecode) throw std::invalid_argument("Cannot schedule a program with null bytecode.");
    auto profile= requestedOptions.enableProfiler ? std::make_shared<ProfileReportStorage>() : nullptr;
    auto handle=submit([bytecode = std::move(bytecode), input = std::move(input), requestedOptions,
                   profile,
                   debugger = std::move(debugger)]
                  (const CancellationToken token, const std::uint64_t contextId,
                   std::ostream& programOutput, MemoryStatistics& memory) mutable
    {
        std::istringstream programInput(std::move(input));
        VMOptions options = requestedOptions;
        options.executionContextId = contextId;
        options.enablePlatformBackend = false;
        options.cancellationToken = token;
        VirtualMachine vm(bytecode, programInput, programOutput, options);
        if (debugger) vm.attachDebugger(debugger.get());
        const auto saveProfile=[&]
        {
            if(!profile)return;
            const auto report=vm.profilerReport();
            std::lock_guard lock(profile->mutex);
            profile->report=report;
        };
        try
        {
            auto result = vm.run();
            saveProfile();
            memory = vm.memoryStatistics();
            return result;
        }
        catch (...)
        {
            saveProfile();
            memory = vm.memoryStatistics();
            throw;
        }
    });
    if(profile)handle.state_->profile=std::move(profile);
    return handle;
}

SchedulerStatistics ExecutionScheduler::statistics() const
{
    std::lock_guard lock(mutex_);
    SchedulerStatistics result;
    result.logicalCpuCount=logicalCpuCount();result.activeWorkerCount=workers_.size();
    result.queuedContextCount=queue_.size();result.runningContextCount=running_;
    result.submittedContextCount=submitted_;result.completedContextCount=completed_;
    result.cancelledContextCount=cancelled_;result.failedContextCount=failed_;
    result.totalQueueWaitNanoseconds=totalQueueWaitNanoseconds_;
    result.totalTaskNanoseconds=totalTaskNanoseconds_;
    result.totalWorkerIdleNanoseconds=totalWorkerIdleNanoseconds_;
    result.totalSchedulerLockWaitNanoseconds=totalSchedulerLockWaitNanoseconds_;
    result.workers=workerStatistics_;
    for(auto& worker:result.workers)
    {
        const auto elapsed=worker.busyNanoseconds+worker.idleNanoseconds;
        worker.utilizationPercent=elapsed==0?0.0:100.0*static_cast<double>(worker.busyNanoseconds)/static_cast<double>(elapsed);
    }
    return result;
}

std::size_t ExecutionScheduler::logicalCpuCount() noexcept
{ return static_cast<std::size_t>(std::thread::hardware_concurrency()); }

std::size_t ExecutionScheduler::recommendedWorkerCount(const std::size_t maximum) noexcept
{
    if (maximum == 0) return 0;
    const auto reported = logicalCpuCount();
    return std::min(std::max<std::size_t>(reported, 1), maximum);
}

void ExecutionScheduler::shutdown()
{
    std::lock_guard shutdownLock(shutdownMutex_);
    std::vector<std::shared_ptr<ExecutionContextState>> contextsToCancel;
    {
        std::lock_guard lock(mutex_);
        if (stopping_ && workers_.empty()) return;
        accepting_ = false;
        stopping_ = true;
        if (options_.shutdownPolicy == ShutdownPolicy::CancelPending)
        {
            for (auto iterator = contexts_.begin(); iterator != contexts_.end();)
            {
                if (auto context = iterator->lock())
                {
                    const auto state = context->executionStatus.load(std::memory_order_acquire);
                    if (state == ExecutionStatus::Queued || state == ExecutionStatus::Running)
                        contextsToCancel.push_back(std::move(context));
                    ++iterator;
                }
                else iterator = contexts_.erase(iterator);
            }
        }
    }
    for (const auto& context : contextsToCancel) context->cancellation.request_stop();
    condition_.notify_all();
    for (auto& worker : workers_) if (worker.joinable()) worker.join();
    {std::lock_guard lock(mutex_);workers_.clear();}
}

void ExecutionScheduler::workerLoop(const std::size_t workerIndex)
{
    while (true)
    {
        std::shared_ptr<ExecutionContextState> context;
        const auto idleStarted=std::chrono::steady_clock::now();
        {
            const auto lockStarted=std::chrono::steady_clock::now();
            std::unique_lock lock(mutex_);
            const auto lockAcquired=std::chrono::steady_clock::now();
            const auto lockWait=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(lockAcquired-lockStarted).count());
            totalSchedulerLockWaitNanoseconds_+=lockWait;
            workerStatistics_[workerIndex].schedulerLockWaitNanoseconds+=lockWait;
            condition_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
            const auto awakened=std::chrono::steady_clock::now();
            const auto idle=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(awakened-idleStarted).count());
            workerStatistics_[workerIndex].idleNanoseconds+=idle;totalWorkerIdleNanoseconds_+=idle;
            if (queue_.empty())
            {
                if (stopping_) return;
                continue;
            }
            context = std::move(queue_.front());
            queue_.pop();
            const auto queueWait=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(awakened-context->enqueuedAt).count());
            totalQueueWaitNanoseconds_+=queueWait;
            workerStatistics_[workerIndex].queueWaitNanoseconds+=queueWait;
            context->queueWaitNanoseconds.store(queueWait,std::memory_order_release);
            if (context->cancellation.token().stop_requested())
            {
                context->executionStatus.store(ExecutionStatus::Cancelled, std::memory_order_release);
                {
                    std::lock_guard contextLock(context->mutex);
                    context->failure = contextFailure(context->contextId, {}, "Execution context cancelled before it started.");
                }
                ++cancelled_;
                try { context->completion.set_exception(cancellationException()); } catch (...) {}
                continue;
            }
            ++running_;
            ++workerStatistics_[workerIndex].tasksStarted;
            context->executionStatus.store(ExecutionStatus::Running, std::memory_order_release);
        }

        {
            std::lock_guard lock(context->mutex);
            context->threadId = std::this_thread::get_id();
        }

        std::ostringstream capturedOutput;
        MemoryStatistics memory;
        const auto taskStarted=std::chrono::steady_clock::now();
        const auto recordTaskTime=[&]
        {
            const auto elapsed=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now()-taskStarted).count());
            totalTaskNanoseconds_+=elapsed;
            workerStatistics_[workerIndex].busyNanoseconds+=elapsed;
            ++workerStatistics_[workerIndex].tasksCompleted;
            context->taskDurationNanoseconds.store(elapsed,std::memory_order_release);
        };
        try
        {
            RuntimeValue value = context->work(context->cancellation.token(), context->contextId, capturedOutput, memory);
            {std::lock_guard lock(context->mutex);context->capturedOutput=capturedOutput.str();context->memory=memory;}
            if (context->cancellation.token().stop_requested())
            {
                context->executionStatus.store(ExecutionStatus::Cancelled, std::memory_order_release);
                {
                    std::lock_guard lock(context->mutex);
                    context->failure = contextFailure(context->contextId, std::this_thread::get_id(), "Execution context cancelled.");
                }
                {
                    std::lock_guard lock(mutex_);
                    recordTaskTime();
                    --running_;
                    ++cancelled_;
                }
                try { context->completion.set_exception(cancellationException()); } catch (...) {}
            }
            else
            {
                context->executionStatus.store(ExecutionStatus::Completed, std::memory_order_release);
                {
                    std::lock_guard lock(mutex_);
                    recordTaskTime();
                    --running_;
                    ++completed_;
                }
                context->completion.set_value(std::move(value));
            }
        }
        catch (...)
        {
            // Keep output produced before a failure available to the joining host.
            const auto exception = std::current_exception();
            std::string message = "Unknown native exception.";
            try { std::rethrow_exception(exception); }
            catch (const std::exception& error) { message = error.what(); }
            catch (...) {}
            const bool cancelled = context->cancellation.token().stop_requested();
            context->executionStatus.store(cancelled ? ExecutionStatus::Cancelled : ExecutionStatus::Failed,
                                           std::memory_order_release);
            {
                std::lock_guard lock(context->mutex);
                context->capturedOutput=capturedOutput.str();
                context->memory=memory;
                context->failure = contextFailure(context->contextId, std::this_thread::get_id(), message);
            }
            {
                std::lock_guard lock(mutex_);
                recordTaskTime();
                --running_;
                if (cancelled) ++cancelled_; else ++failed_;
            }
            if (cancelled)
            {
                try { context->completion.set_exception(cancellationException()); } catch (...) {}
            }
            else
            {
                try { context->completion.set_exception(exception); } catch (...) {}
            }
        }
        condition_.notify_all();
    }
}
} // namespace wobble
