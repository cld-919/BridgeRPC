#pragma once

#include <chrono>

namespace bridgerpc {

using RpcClock = std::chrono::steady_clock;
using RpcDeadline = RpcClock::time_point;

} // namespace bridgerpc
