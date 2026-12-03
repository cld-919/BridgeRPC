add_library(bridgerpc_protocol STATIC protocol/frame_codec.cc)
target_include_directories(bridgerpc_protocol PUBLIC "${PROJECT_SOURCE_DIR}/include")

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(bridgerpc_protocol PRIVATE -Wall -Wextra -Wpedantic)
elseif(MSVC)
    target_compile_options(bridgerpc_protocol PRIVATE /W4)
endif()
