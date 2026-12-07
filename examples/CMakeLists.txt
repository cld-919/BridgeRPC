add_executable(bridgerpc_bootstrap bootstrap/main.cc)
target_compile_definitions(
    bridgerpc_bootstrap PRIVATE BRIDGERPC_VERSION="${PROJECT_VERSION}"
)

add_executable(protobuf_roundtrip protobuf/roundtrip.cc)
target_link_libraries(protobuf_roundtrip PRIVATE bridgerpc_proto)

set(bridgerpc_examples bridgerpc_bootstrap protobuf_roundtrip)
if(TARGET bridgerpc_client)
    add_executable(rpc_echo_client echo/client.cc)
    target_link_libraries(rpc_echo_client PRIVATE bridgerpc_client)
    if(BRIDGERPC_ENABLE_ZOOKEEPER)
        target_link_libraries(rpc_echo_client PRIVATE bridgerpc_zookeeper)
        target_compile_definitions(rpc_echo_client PRIVATE BRIDGERPC_WITH_ZOOKEEPER=1)
    endif()
    list(APPEND bridgerpc_examples rpc_echo_client)
endif()

if(BRIDGERPC_ENABLE_MUDUO)
    add_executable(muduo_loopback muduo/loopback.cc)
    target_link_libraries(muduo_loopback PRIVATE bridgerpc_protocol bridgerpc_muduo)
    target_include_directories(muduo_loopback PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

    add_executable(rpc_echo_server echo/server.cc)
    target_link_libraries(rpc_echo_server PRIVATE bridgerpc_muduo)
    if(BRIDGERPC_ENABLE_ZOOKEEPER)
        target_link_libraries(rpc_echo_server PRIVATE bridgerpc_zookeeper)
        target_compile_definitions(rpc_echo_server PRIVATE BRIDGERPC_WITH_ZOOKEEPER=1)
    endif()
    list(APPEND bridgerpc_examples muduo_loopback rpc_echo_server)
endif()

foreach(example_target IN LISTS bridgerpc_examples)
    set_target_properties(
        ${example_target}
        PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    )
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${example_target} PRIVATE -Wall -Wextra -Wpedantic)
    elseif(MSVC)
        target_compile_options(${example_target} PRIVATE /W4)
    endif()
endforeach()

if(BUILD_TESTING)
    add_test(NAME protobuf_roundtrip_example COMMAND protobuf_roundtrip)
    set_tests_properties(
        protobuf_roundtrip_example
        PROPERTIES PASS_REGULAR_EXPRESSION "Response payload: hello BridgeRPC"
    )
    if(BRIDGERPC_ENABLE_MUDUO)
        add_test(NAME muduo_loopback COMMAND muduo_loopback)
        set_tests_properties(muduo_loopback PROPERTIES TIMEOUT 10)
    endif()
endif()
