find_package(Protobuf REQUIRED MODULE)
if(NOT Protobuf_PROTOC_EXECUTABLE)
    message(FATAL_ERROR "protoc was not found. Install protobuf-compiler.")
endif()

protobuf_generate_cpp(
    BRIDGERPC_PROTO_SOURCES BRIDGERPC_PROTO_HEADERS
    echo.proto rpc_envelope.proto
)

add_library(bridgerpc_proto STATIC
    ${BRIDGERPC_PROTO_SOURCES}
    ${BRIDGERPC_PROTO_HEADERS}
)
target_include_directories(bridgerpc_proto PUBLIC "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(bridgerpc_proto PUBLIC protobuf::libprotobuf)
