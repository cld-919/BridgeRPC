add_library(bridgerpc_protocol STATIC protocol/frame_codec.cc)
target_include_directories(bridgerpc_protocol PUBLIC "${PROJECT_SOURCE_DIR}/include")

add_library(bridgerpc_controller STATIC rpc_controller.cc)
target_include_directories(bridgerpc_controller PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(bridgerpc_controller PUBLIC bridgerpc_proto)

add_library(bridgerpc_provider STATIC server/rpc_provider.cc)
target_include_directories(bridgerpc_provider PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(bridgerpc_provider PUBLIC bridgerpc_proto PRIVATE bridgerpc_controller)

set(bridgerpc_libraries bridgerpc_protocol bridgerpc_controller bridgerpc_provider)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_library(bridgerpc_client STATIC client/rpc_channel.cc client/tcp_transport.cc)
    target_link_libraries(bridgerpc_client PUBLIC bridgerpc_controller PRIVATE bridgerpc_protocol)
    list(APPEND bridgerpc_libraries bridgerpc_client)
endif()

if(BRIDGERPC_ENABLE_MUDUO)
    add_library(bridgerpc_muduo STATIC server/muduo_rpc_server.cc)
    target_link_libraries(bridgerpc_muduo
        PUBLIC bridgerpc_provider Muduo::Net
        PRIVATE bridgerpc_protocol
    )
    list(APPEND bridgerpc_libraries bridgerpc_muduo)
endif()

if(BRIDGERPC_ENABLE_ZOOKEEPER)
    add_library(bridgerpc_zookeeper STATIC discovery/zookeeper_registry.cc)
    target_include_directories(bridgerpc_zookeeper PUBLIC "${PROJECT_SOURCE_DIR}/include")
    target_link_libraries(bridgerpc_zookeeper PRIVATE ZooKeeper::Client Threads::Threads)
    list(APPEND bridgerpc_libraries bridgerpc_zookeeper)
endif()

foreach(library_target IN LISTS bridgerpc_libraries)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${library_target} PRIVATE -Wall -Wextra -Wpedantic)
    elseif(MSVC)
        target_compile_options(${library_target} PRIVATE /W4)
    endif()
endforeach()
