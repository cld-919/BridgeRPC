find_package(Threads REQUIRED)

add_executable(rpc_echo_bench echo_bench.cc)
target_link_libraries(rpc_echo_bench PRIVATE bridgerpc_client Threads::Threads)
set_target_properties(rpc_echo_bench PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(rpc_echo_bench PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BUILD_TESTING AND TARGET rpc_echo_server)
    add_test(NAME rpc_concurrent_echo
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/run_echo.sh" smoke $<TARGET_FILE_DIR:rpc_echo_bench>)
    set_tests_properties(rpc_concurrent_echo PROPERTIES TIMEOUT 25)
endif()
