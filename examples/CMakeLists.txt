add_executable(bridgerpc_bootstrap bootstrap/main.cc)
target_compile_definitions(
    bridgerpc_bootstrap PRIVATE BRIDGERPC_VERSION="${PROJECT_VERSION}"
)

add_executable(protobuf_roundtrip protobuf/roundtrip.cc)
target_link_libraries(protobuf_roundtrip PRIVATE bridgerpc_proto)

foreach(example_target IN ITEMS bridgerpc_bootstrap protobuf_roundtrip)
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
endif()
