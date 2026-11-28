#include "Library/Gpu/ComputeRHI.hpp"

#include <array>
#include <iostream>
#include <span>
#include <stdexcept>

int main()
{
    using namespace wobble::gpu;
    auto gpu=createComputeRHI();
    if(!gpu)
    {
        std::cerr<<"No supported GPU compute backend is available.\n";
        return 1;
    }

    constexpr std::size_t count=1024;
    std::array<float,count> left{},right{},result{};
    for(std::size_t i=0;i<count;++i){left[i]=static_cast<float>(i);right[i]=static_cast<float>(count-i);}

    constexpr std::string_view shader=R"metal(
        #include <metal_stdlib>
        using namespace metal;

        kernel void addArrays(
            device const float* left [[buffer(0)]],
            device const float* right [[buffer(1)]],
            device float* result [[buffer(2)]],
            uint index [[thread_position_in_grid]])
        {
            if (index < 1024) result[index] = left[index] + right[index];
        }
    )metal";

    try
    {
        auto leftBuffer=gpu->createBuffer(sizeof(left),left.data());
        auto rightBuffer=gpu->createBuffer(sizeof(right),right.data());
        auto resultBuffer=gpu->createBuffer(sizeof(result));
        auto kernel=gpu->createKernel(shader,"addArrays");
        const std::array bindings={BufferBinding{0,leftBuffer},BufferBinding{1,rightBuffer},BufferBinding{2,resultBuffer}};
        gpu->dispatch(kernel,bindings,DispatchSize{16,1,1},DispatchSize{64,1,1});
        gpu->readBuffer(resultBuffer,0,std::as_writable_bytes(std::span{result}));
        std::cout<<"Backend: "<<gpu->backendName()<<"; result[0]="<<result[0]<<"; result[1023]="<<result[1023]<<'\n';
    }
    catch(const std::exception& error)
    {
        std::cerr<<"GPU compute failed: "<<error.what()<<'\n';
        return 1;
    }
    return 0;
}
