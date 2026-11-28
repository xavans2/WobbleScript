cmake_minimum_required(VERSION 3.20)
project(WobbleScript LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)
add_subdirectory(Compiler)

if(BUILD_TESTING)
    add_subdirectory(Tests)
endif()
