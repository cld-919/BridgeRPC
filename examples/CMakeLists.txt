add_executable(bridgerpc_bootstrap bootstrap/main.cc)

target_compile_definitions(
    bridgerpc_bootstrap PRIVATE BRIDGERPC_VERSION="${PROJECT_VERSION}"
)
set_target_properties(
    bridgerpc_bootstrap
    PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(bridgerpc_bootstrap PRIVATE -Wall -Wextra -Wpedantic)
elseif(MSVC)
    target_compile_options(bridgerpc_bootstrap PRIVATE /W4)
endif()
