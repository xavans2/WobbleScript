#pragma once

#include "../../Compiler/Parser/AST.hpp"
#include <cstddef>
#include <cstdint>
#include <string>

namespace wobble
{
enum class AllocationOwner : std::uint8_t { Manual, Managed };
struct Allocation
{
    std::uint64_t id = 0;
    std::size_t sizeBytes = 0;
    std::string type;
    std::size_t elementCount = 0;
    AllocationOwner owner = AllocationOwner::Manual;
    bool marked = false;
    SourceLocation location;
};
struct MemoryStatistics
{
    std::size_t manualAllocatedBytes = 0;
    std::size_t managedAllocatedBytes = 0;
    std::size_t peakMemoryBytes = 0;
    std::size_t activeAllocations = 0;
    std::size_t managedObjectCount = 0;
    std::uint64_t totalAllocationCount = 0;
    std::uint64_t totalDeallocationCount = 0;
    std::uint64_t collectionCount = 0;
    [[nodiscard]] std::size_t allocatedBytes() const noexcept { return manualAllocatedBytes + managedAllocatedBytes; }
};
}
