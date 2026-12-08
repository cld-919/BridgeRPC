#include "tcp_transport.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <limits>

#include <poll.h>
#include <sys/socket.h>

namespace bridgerpc::detail {
namespace {

IoResult WaitFor(int fd, short events, RpcDeadline deadline)
{
    for (;;) {
        const auto now = RpcClock::now();
        if (now >= deadline) {
            return {IoStatus::kTimeout};
        }

        const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - now);
        const auto wait = std::min(remaining, std::chrono::milliseconds(std::numeric_limits<int>::max()));
        pollfd event{fd, events, 0};
        const int ready = ::poll(&event, 1, static_cast<int>(wait.count()));
        if (ready > 0) {
            if (RpcClock::now() >= deadline) {
                return {IoStatus::kTimeout};
            }
            if (event.revents & POLLNVAL) {
                return {IoStatus::kError, EBADF};
            }
            // A hangup or socket error also needs the caller to inspect the socket.
            return {IoStatus::kOk};
        }
        if (ready < 0 && errno != EINTR) {
            return {IoStatus::kError, errno};
        }
    }
}

} // namespace

IoResult Connect(int fd, const sockaddr_in& address, RpcDeadline deadline)
{
    if (RpcClock::now() >= deadline) {
        return {IoStatus::kTimeout};
    }
    if (::connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0) {
        return {IoStatus::kOk};
    }
    if (errno != EINPROGRESS && errno != EINTR) {
        return {IoStatus::kError, errno};
    }

    const auto ready = WaitFor(fd, POLLOUT, deadline);
    if (ready.status != IoStatus::kOk) {
        return ready;
    }

    int error = 0;
    socklen_t size = sizeof error;
    if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) != 0) {
        return {IoStatus::kError, errno};
    }
    if (error != 0) {
        return {IoStatus::kError, error};
    }
    return {IoStatus::kOk};
}

IoResult WriteAll(int fd, std::string_view data, RpcDeadline deadline)
{
    while (!data.empty()) {
        if (RpcClock::now() >= deadline) {
            return {IoStatus::kTimeout};
        }
        const auto count = ::send(fd, data.data(), data.size(), MSG_NOSIGNAL);
        if (count > 0) {
            data.remove_prefix(static_cast<std::size_t>(count));
            continue;
        }
        if (count == 0) {
            return {IoStatus::kClosed};
        }
        const int error = errno;
        if (error == EINTR) {
            continue;
        }
        if (error != EAGAIN && error != EWOULDBLOCK) {
            return {IoStatus::kError, error};
        }
        const auto ready = WaitFor(fd, POLLOUT, deadline);
        if (ready.status != IoStatus::kOk) {
            return ready;
        }
    }
    return {IoStatus::kOk};
}

IoResult ReadExactly(int fd, char* data, std::size_t size, RpcDeadline deadline)
{
    while (size != 0) {
        if (RpcClock::now() >= deadline) {
            return {IoStatus::kTimeout};
        }
        const auto count = ::recv(fd, data, size, 0);
        if (count > 0) {
            data += count;
            size -= static_cast<std::size_t>(count);
            continue;
        }
        if (count == 0) {
            return {IoStatus::kClosed};
        }
        const int error = errno;
        if (error == EINTR) {
            continue;
        }
        if (error != EAGAIN && error != EWOULDBLOCK) {
            return {IoStatus::kError, error};
        }
        const auto ready = WaitFor(fd, POLLIN, deadline);
        if (ready.status != IoStatus::kOk) {
            return ready;
        }
    }
    return {IoStatus::kOk};
}

} // namespace bridgerpc::detail
