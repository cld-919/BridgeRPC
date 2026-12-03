add_executable(protobuf_contract_test protobuf_contract_test.cc)
target_link_libraries(protobuf_contract_test PRIVATE bridgerpc_proto)

add_executable(frame_codec_test frame_codec_test.cc)
target_link_libraries(frame_codec_test PRIVATE bridgerpc_protocol)

foreach(test_target IN ITEMS protobuf_contract_test frame_codec_test)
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
