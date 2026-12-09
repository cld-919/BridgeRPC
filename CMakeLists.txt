cmake_minimum_required(VERSION 3.16)
project(BridgeRPC VERSION 0.1.0 LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
    message(FATAL_ERROR "Use an out-of-source build: cmake -S . -B build")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(CTest)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(BRIDGERPC_ENABLE_MUDUO "Build muduo networking targets on Linux" OFF)
if(BRIDGERPC_ENABLE_MUDUO)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "Muduo networking targets require Linux or WSL.")
    endif()
    find_package(Muduo REQUIRED)
endif()

option(BRIDGERPC_ENABLE_ZOOKEEPER "Build ZooKeeper service discovery on Linux" OFF)
if(BRIDGERPC_ENABLE_ZOOKEEPER)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "ZooKeeper discovery targets require Linux or WSL.")
    endif()
    find_package(Threads REQUIRED)
    find_package(ZooKeeper REQUIRED)
endif()

add_subdirectory(proto)
add_subdirectory(src)
add_subdirectory(examples)

option(BRIDGERPC_BUILD_BENCHMARKS "Build the Linux loopback RPC benchmark" OFF)
if(BRIDGERPC_BUILD_BENCHMARKS)
    if(NOT TARGET bridgerpc_client)
        message(FATAL_ERROR "The RPC benchmark requires Linux or WSL.")
    endif()
    add_subdirectory(benchmarks)
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
