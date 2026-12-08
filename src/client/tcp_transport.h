#pragma once

#include <cstddef>
#include <string_view>

#include <netinet/in.h>

#include "bridgerpc/rpc_deadline.h"

namespace bridgerpc::detail {

// These operations require a nonblocking file descriptor.
enum class IoStatus { kOk, kTimeout, kClosed, kError };

struct IoResult {
    IoStatus status;
    int error = 0;
};

IoResult Connect(int fd, const sockaddr_in& address, RpcDeadline deadline);
IoResult WriteAll(int fd, std::string_view data, RpcDeadline deadline);
IoResult ReadExactly(int fd, char* data, std::size_t size, RpcDeadline deadline);

} // namespace bridgerpc::detail
