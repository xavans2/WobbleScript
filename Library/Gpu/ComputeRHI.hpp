#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>

namespace wobble::gpu
{
struct DispatchSize
{
    std::uint32_t x = 1;
    std::uint32_t y = 1;
    std::uint32_t z = 1;
};

class Buffer
{
public:
    virtual ~Buffer() = default;
    [[nodiscard]] virtual std::size_t byteSize() const noexcept = 0;
};

class ComputeKernel
{
public:
    virtual ~ComputeKernel() = default;
};

struct BufferBinding
{
    std::uint32_t index = 0;
    std::shared_ptr<Buffer> buffer;
};

// Compute-only RHI surface. Shaders and threadgroup sizes are backend-specific.
class ComputeRHI
{
public:
    virtual ~ComputeRHI() = default;
    [[nodiscard]] virtual std::shared_ptr<Buffer> createBuffer(
        std::size_t bytes, const void* initialData = nullptr) = 0;
    [[nodiscard]] virtual std::shared_ptr<ComputeKernel> createKernel(
        std::string_view source, std::string_view entryPoint = "main") = 0;
    virtual void writeBuffer(const std::shared_ptr<Buffer>& buffer,
                             std::size_t offset, std::span<const std::byte> data) = 0;
    virtual void readBuffer(const std::shared_ptr<Buffer>& buffer,
                            std::size_t offset, std::span<std::byte> destination) = 0;
    virtual void dispatch(const std::shared_ptr<ComputeKernel>& kernel,
                         std::span<const BufferBinding> buffers,
                         DispatchSize threadgroups, DispatchSize threadsPerGroup) = 0;
    virtual void waitIdle() = 0;
    [[nodiscard]] virtual std::string_view backendName() const noexcept = 0;
};

// Returns a platform GPU backend when one is compiled and available, otherwise nullptr.
[[nodiscard]] std::unique_ptr<ComputeRHI> createComputeRHI();
} // namespace wobble::gpu
