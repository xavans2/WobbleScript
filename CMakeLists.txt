cmake_minimum_required(VERSION 3.20)
project(WobbleScript LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)
add_subdirectory(Compiler)

add_executable(GpuComputeExample Examples/gpu_compute.cpp)
target_link_libraries(GpuComputeExample PRIVATE wobble_gpu)
if(MSVC)
    target_compile_options(GpuComputeExample PRIVATE /W4 /permissive-)
else()
    target_compile_options(GpuComputeExample PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BUILD_TESTING)
    add_subdirectory(Tests)
endif()
