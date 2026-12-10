add_executable(protobuf_contract_test protobuf_contract_test.cc)
target_link_libraries(protobuf_contract_test PRIVATE bridgerpc_proto)

add_executable(frame_codec_test frame_codec_test.cc)
target_link_libraries(frame_codec_test PRIVATE bridgerpc_protocol)

add_executable(rpc_provider_test rpc_provider_test.cc)
target_link_libraries(rpc_provider_test PRIVATE bridgerpc_provider)

set(bridgerpc_tests protobuf_contract_test frame_codec_test rpc_provider_test)
if(TARGET bridgerpc_client)
    find_package(Threads REQUIRED)
    add_executable(rpc_timeout_test rpc_timeout_test.cc)
    target_include_directories(rpc_timeout_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_link_libraries(rpc_timeout_test PRIVATE bridgerpc_client bridgerpc_protocol Threads::Threads)
    list(APPEND bridgerpc_tests rpc_timeout_test)
    add_test(NAME rpc_timeout COMMAND rpc_timeout_test)
    set_tests_properties(rpc_timeout PROPERTIES TIMEOUT 12)
endif()
if(BRIDGERPC_ENABLE_MUDUO)
    add_executable(rpc_channel_test rpc_channel_test.cc)
    target_link_libraries(rpc_channel_test PRIVATE bridgerpc_client bridgerpc_muduo Threads::Threads)

    add_executable(rpc_protocol_test rpc_protocol_test.cc)
    target_link_libraries(rpc_protocol_test PRIVATE bridgerpc_protocol bridgerpc_muduo Threads::Threads)
    list(APPEND bridgerpc_tests rpc_channel_test rpc_protocol_test)
endif()

if(BRIDGERPC_ENABLE_ZOOKEEPER)
    add_executable(zookeeper_registry_test zookeeper_registry_test.cc)
    target_link_libraries(zookeeper_registry_test PRIVATE bridgerpc_zookeeper Threads::Threads)
    list(APPEND bridgerpc_tests zookeeper_registry_test)

    set(BRIDGERPC_TEST_ZOOKEEPER "" CACHE STRING "ZooKeeper ensemble for local integration tests")
    if(BRIDGERPC_TEST_ZOOKEEPER)
        add_test(NAME zookeeper_registry
            COMMAND zookeeper_registry_test "${BRIDGERPC_TEST_ZOOKEEPER}")
        set_tests_properties(zookeeper_registry PROPERTIES TIMEOUT 30)
    endif()
endif()

foreach(test_target IN LISTS bridgerpc_tests)
    set_target_properties(${test_target}
        PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    )
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${test_target} PRIVATE -Wall -Wextra -Wpedantic)
    elseif(MSVC)
        target_compile_options(${test_target} PRIVATE /W4)
    endif()
endforeach()

add_test(NAME protobuf_contract COMMAND protobuf_contract_test)
add_test(NAME frame_codec COMMAND frame_codec_test)
add_test(NAME rpc_provider COMMAND rpc_provider_test)

if(BRIDGERPC_ENABLE_MUDUO)
    add_test(NAME rpc_echo_cli
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/run_fixed_echo.sh"
            $<TARGET_FILE:rpc_echo_server> $<TARGET_FILE:rpc_echo_client>)
    set_tests_properties(rpc_echo_cli PROPERTIES TIMEOUT 12)
    add_test(NAME rpc_channel COMMAND rpc_channel_test)
    add_test(NAME rpc_protocol COMMAND rpc_protocol_test)
    set_tests_properties(rpc_channel rpc_protocol PROPERTIES TIMEOUT 12)
endif()
