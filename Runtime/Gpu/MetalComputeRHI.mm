#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include "../../Library/Gpu/ComputeRHI.hpp"

#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>

namespace wobble::gpu
{
namespace
{
std::string errorText(NSError* error,const char* fallback)
{
    if(error==nil)return fallback;
    const char* message=error.localizedDescription.UTF8String;
    return message?message:fallback;
}

class MetalBuffer final:public Buffer
{
public:
    explicit MetalBuffer(id<MTLBuffer> value):buffer(std::move(value)){}
    [[nodiscard]] std::size_t byteSize()const noexcept override{return buffer.length;}
    __strong id<MTLBuffer> buffer;
};

class MetalKernel final:public ComputeKernel
{
public:
    explicit MetalKernel(id<MTLComputePipelineState> value):pipeline(std::move(value)){}
    __strong id<MTLComputePipelineState> pipeline;
};

class MetalComputeRHI final:public ComputeRHI
{
public:
    MetalComputeRHI():device_(MTLCreateSystemDefaultDevice())
    {
        if(device_==nil)throw std::runtime_error("No Metal-compatible GPU is available.");
        queue_=[device_ newCommandQueue];
        if(queue_==nil)throw std::runtime_error("Metal could not create a compute command queue.");
    }

    [[nodiscard]] std::shared_ptr<Buffer> createBuffer(const std::size_t bytes,const void* initialData)override
    {
        if(bytes==0)throw std::invalid_argument("GPU buffer size must be greater than zero.");
        id<MTLBuffer> buffer=[device_ newBufferWithLength:bytes options:MTLResourceStorageModeShared];
        if(buffer==nil)throw std::runtime_error("Metal could not allocate a shared GPU buffer.");
        if(initialData)std::memcpy(buffer.contents,initialData,bytes);
        return std::make_shared<MetalBuffer>(buffer);
    }

    [[nodiscard]] std::shared_ptr<ComputeKernel> createKernel(const std::string_view source,
                                                               const std::string_view entryPoint)override
    {
        if(source.empty()||entryPoint.empty())throw std::invalid_argument("Compute shader source and entry point cannot be empty.");
        const std::string sourceText(source),functionName(entryPoint);
        NSString* sourceString=[[NSString alloc] initWithBytes:sourceText.data() length:sourceText.size() encoding:NSUTF8StringEncoding];
        NSString* nameString=[[NSString alloc] initWithBytes:functionName.data() length:functionName.size() encoding:NSUTF8StringEncoding];
        if(sourceString==nil||nameString==nil)throw std::invalid_argument("Metal shader source must be valid UTF-8.");
        NSError* error=nil;
        id<MTLLibrary> library=[device_ newLibraryWithSource:sourceString options:nil error:&error];
        if(library==nil)throw std::runtime_error(errorText(error,"Metal shader compilation failed."));
        id<MTLFunction> function=[library newFunctionWithName:nameString];
        if(function==nil)throw std::runtime_error("Metal shader entry point was not found.");
        id<MTLComputePipelineState> pipeline=[device_ newComputePipelineStateWithFunction:function error:&error];
        if(pipeline==nil)throw std::runtime_error(errorText(error,"Metal compute pipeline creation failed."));
        return std::make_shared<MetalKernel>(pipeline);
    }

    void writeBuffer(const std::shared_ptr<Buffer>& buffer,const std::size_t offset,
                     const std::span<const std::byte> data)override
    {
        const auto metalBuffer=std::dynamic_pointer_cast<MetalBuffer>(buffer);
        if(!metalBuffer)throw std::invalid_argument("Buffer belongs to a different GPU backend.");
        if(offset>metalBuffer->byteSize()||data.size()>metalBuffer->byteSize()-offset)
            throw std::out_of_range("GPU buffer write exceeds the buffer size.");
        std::memcpy(static_cast<std::byte*>(metalBuffer->buffer.contents)+offset,data.data(),data.size());
    }

    void readBuffer(const std::shared_ptr<Buffer>& buffer,const std::size_t offset,
                    const std::span<std::byte> destination)override
    {
        const auto metalBuffer=std::dynamic_pointer_cast<MetalBuffer>(buffer);
        if(!metalBuffer)throw std::invalid_argument("Buffer belongs to a different GPU backend.");
        if(offset>metalBuffer->byteSize()||destination.size()>metalBuffer->byteSize()-offset)
            throw std::out_of_range("GPU buffer read exceeds the buffer size.");
        waitIdle();
        std::memcpy(destination.data(),static_cast<const std::byte*>(metalBuffer->buffer.contents)+offset,destination.size());
    }

    void dispatch(const std::shared_ptr<ComputeKernel>& kernel,
                  const std::span<const BufferBinding> buffers,
                  const DispatchSize threadgroups,const DispatchSize threadsPerGroup)override
    {
        const auto metalKernel=std::dynamic_pointer_cast<MetalKernel>(kernel);
        if(!metalKernel)throw std::invalid_argument("Compute kernel belongs to a different GPU backend.");
        if(threadgroups.x==0||threadgroups.y==0||threadgroups.z==0||
           threadsPerGroup.x==0||threadsPerGroup.y==0||threadsPerGroup.z==0)
            throw std::invalid_argument("GPU dispatch dimensions must be greater than zero.");
        id<MTLCommandBuffer> command=[queue_ commandBuffer];
        id<MTLComputeCommandEncoder> encoder=[command computeCommandEncoder];
        if(command==nil||encoder==nil)throw std::runtime_error("Metal could not create a compute command encoder.");
        [encoder setComputePipelineState:metalKernel->pipeline];
        for(const auto& binding:buffers)
        {
            const auto metalBuffer=std::dynamic_pointer_cast<MetalBuffer>(binding.buffer);
            if(!metalBuffer)throw std::invalid_argument("Buffer binding belongs to a different GPU backend.");
            [encoder setBuffer:metalBuffer->buffer offset:0 atIndex:binding.index];
        }
        [encoder dispatchThreadgroups:MTLSizeMake(threadgroups.x,threadgroups.y,threadgroups.z)
                threadsPerThreadgroup:MTLSizeMake(threadsPerGroup.x,threadsPerGroup.y,threadsPerGroup.z)];
        [encoder endEncoding];
        [command commit];
        [command waitUntilCompleted];
        if(command.status==MTLCommandBufferStatusError)
            throw std::runtime_error(errorText(command.error,"Metal GPU compute dispatch failed."));
    }

    void waitIdle()override
    {
        id<MTLCommandBuffer> command=[queue_ commandBuffer];
        if(command==nil)throw std::runtime_error("Metal could not create a synchronization command.");
        [command commit];[command waitUntilCompleted];
        if(command.status==MTLCommandBufferStatusError)
            throw std::runtime_error(errorText(command.error,"Metal GPU synchronization failed."));
    }

    [[nodiscard]] std::string_view backendName()const noexcept override{return "Metal Compute";}

private:
    __strong id<MTLDevice> device_;
    __strong id<MTLCommandQueue> queue_;
};
} // namespace

std::unique_ptr<ComputeRHI> createMetalComputeRHI()
{
    try{return std::make_unique<MetalComputeRHI>();}
    catch(const std::runtime_error&){return nullptr;}
}
} // namespace wobble::gpu
