add_executable(protobuf_contract_test protobuf_contract_test.cc)
target_link_libraries(protobuf_contract_test PRIVATE bridgerpc_proto)
set_target_properties(
    protobuf_contract_test
    PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(protobuf_contract_test PRIVATE -Wall -Wextra -Wpedantic)
elseif(MSVC)
    target_compile_options(protobuf_contract_test PRIVATE /W4)
endif()

add_test(NAME protobuf_contract COMMAND protobuf_contract_test)
