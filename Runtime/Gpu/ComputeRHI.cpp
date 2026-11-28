#include "../../Library/Gpu/ComputeRHI.hpp"

namespace wobble::gpu
{
#if defined(__APPLE__)
std::unique_ptr<ComputeRHI> createMetalComputeRHI();
#endif

std::unique_ptr<ComputeRHI> createComputeRHI()
{
#if defined(__APPLE__)
    return createMetalComputeRHI();
#else
    return nullptr;
#endif
}
} // namespace wobble::gpu
