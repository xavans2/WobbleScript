#pragma once

#include "Allocation.hpp"
#include "../RuntimeValue.hpp"
#include <functional>
#include <unordered_map>
#include <vector>

namespace wobble
{
class MemoryManager final
{
public:
    explicit MemoryManager(std::size_t managedThreshold = 64) : threshold_(managedThreshold) {}
    void track(Allocation allocation);
    [[nodiscard]] const Allocation& get(std::uint64_t id) const;
    [[nodiscard]] Allocation& get(std::uint64_t id);
    void deallocate(std::uint64_t id);
    [[nodiscard]] bool shouldCollect() const noexcept;
    [[nodiscard]] std::vector<std::uint64_t> collect(
        const std::vector<RuntimeValue>& roots,
        const std::function<std::vector<RuntimeValue>(std::uint64_t)>& children);
    [[nodiscard]] const MemoryStatistics& statistics() const noexcept { return stats_; }
    [[nodiscard]] std::vector<Allocation> activeAllocations() const;
    [[nodiscard]] std::size_t objectCount() const noexcept { return stats_.managedObjectCount; }
    void setThreshold(std::size_t count) noexcept { threshold_ = count; }
private:
    std::unordered_map<std::uint64_t, Allocation> allocations_;
    MemoryStatistics stats_;
    std::size_t threshold_;
    std::size_t managedSinceCollection_ = 0;
};
}
