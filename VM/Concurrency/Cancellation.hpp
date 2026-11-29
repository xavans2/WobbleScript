#pragma once

#include <atomic>
#include <memory>
#include <utility>

namespace wobble
{
class CancellationSource;

class CancellationToken final
{
public:
    CancellationToken() = default;
    [[nodiscard]] bool stop_requested() const noexcept
    { return requested_ && requested_->load(std::memory_order_acquire); }

private:
    explicit CancellationToken(std::shared_ptr<std::atomic_bool> requested)
        : requested_(std::move(requested)) {}
    std::shared_ptr<std::atomic_bool> requested_;
    friend class CancellationSource;
};

class CancellationSource final
{
public:
    CancellationSource() : requested_(std::make_shared<std::atomic_bool>(false)) {}
    [[nodiscard]] CancellationToken token() const noexcept { return CancellationToken(requested_); }
    void request_stop() noexcept { requested_->store(true, std::memory_order_release); }

private:
    std::shared_ptr<std::atomic_bool> requested_;
};
} // namespace wobble
