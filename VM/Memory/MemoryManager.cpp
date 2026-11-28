#include "MemoryManager.hpp"
#include <stdexcept>
#include <unordered_set>

namespace wobble
{
void MemoryManager::track(Allocation allocation)
{
    if (allocations_.contains(allocation.id)) throw std::logic_error("Duplicate allocation handle.");
    if (allocation.owner == AllocationOwner::Managed) { stats_.managedAllocatedBytes += allocation.sizeBytes; ++stats_.managedObjectCount; ++managedSinceCollection_; }
    else stats_.manualAllocatedBytes += allocation.sizeBytes;
    ++stats_.totalAllocationCount; ++stats_.activeAllocations;
    if (stats_.allocatedBytes() > stats_.peakMemoryBytes) stats_.peakMemoryBytes = stats_.allocatedBytes();
    allocations_.emplace(allocation.id, std::move(allocation));
}
const Allocation& MemoryManager::get(const std::uint64_t id) const
{ const auto it=allocations_.find(id);if(it==allocations_.end())throw std::out_of_range("Invalid or freed memory handle.");return it->second; }
Allocation& MemoryManager::get(const std::uint64_t id)
{ return const_cast<Allocation&>(static_cast<const MemoryManager&>(*this).get(id)); }
void MemoryManager::deallocate(const std::uint64_t id)
{
    const auto it=allocations_.find(id);if(it==allocations_.end())throw std::out_of_range("Invalid or already freed memory handle.");
    if(it->second.owner==AllocationOwner::Managed){stats_.managedAllocatedBytes-=it->second.sizeBytes;--stats_.managedObjectCount;}
    else stats_.manualAllocatedBytes-=it->second.sizeBytes;
    allocations_.erase(it);--stats_.activeAllocations;++stats_.totalDeallocationCount;
}
bool MemoryManager::shouldCollect() const noexcept
{ return threshold_>0 && managedSinceCollection_>=threshold_; }
std::vector<std::uint64_t> MemoryManager::collect(const std::vector<RuntimeValue>& roots,
    const std::function<std::vector<RuntimeValue>(std::uint64_t)>& children)
{
    std::unordered_set<std::uint64_t> visited;
    std::vector<std::uint64_t> work;
    auto enqueue=[&](const RuntimeValue& v){if(v.isHeapReference())work.push_back(std::get<HeapReference>(v.storage()).id);};
    for(const auto& root:roots)enqueue(root);
    while(!work.empty())
    {
        const auto id=work.back();work.pop_back();if(!visited.insert(id).second)continue;
        auto found=allocations_.find(id);if(found==allocations_.end())continue;
        found->second.marked=true;
        for(const auto& child:children(id))enqueue(child);
    }
    std::vector<std::uint64_t> swept;
    for(auto& [id,allocation]:allocations_)
    {
        if(allocation.owner==AllocationOwner::Managed && !allocation.marked)swept.push_back(id);
        allocation.marked=false;
    }
    for(const auto id:swept)deallocate(id);
    ++stats_.collectionCount;
    managedSinceCollection_=0;
    return swept;
}

std::vector<Allocation> MemoryManager::activeAllocations() const
{
    std::vector<Allocation> result;result.reserve(allocations_.size());
    for(const auto& [_,allocation]:allocations_)result.push_back(allocation);
    return result;
}
}
