find_path(Muduo_INCLUDE_DIR NAMES muduo/net/TcpServer.h)
find_library(Muduo_NET_LIBRARY NAMES muduo_net)
find_library(Muduo_BASE_LIBRARY NAMES muduo_base)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(
    Muduo
    REQUIRED_VARS Muduo_INCLUDE_DIR Muduo_NET_LIBRARY Muduo_BASE_LIBRARY
)
mark_as_advanced(Muduo_INCLUDE_DIR Muduo_NET_LIBRARY Muduo_BASE_LIBRARY)

if(Muduo_FOUND AND NOT TARGET Muduo::Net)
    find_package(Boost REQUIRED)
    find_package(Threads REQUIRED)

    add_library(Muduo::Net UNKNOWN IMPORTED)
    set_target_properties(Muduo::Net PROPERTIES
        IMPORTED_LOCATION "${Muduo_NET_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${Muduo_INCLUDE_DIR}"
        INTERFACE_LINK_LIBRARIES "${Muduo_BASE_LIBRARY};Boost::boost;Threads::Threads;rt"
    )
endif()
