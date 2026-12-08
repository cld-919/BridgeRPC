#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <variant>

#include "bridgerpc/rpc_deadline.h"

namespace bridgerpc {

struct RpcEndpoint {
    std::string ipv4_address;
    std::uint16_t port = 0;
};

struct ResolveTimeout {};

// An endpoint, a discovery error, or expiry of the call's deadline.
using ResolveResult = std::variant<RpcEndpoint, std::string, ResolveTimeout>;
using EndpointResolver = std::function<ResolveResult(std::string_view service_name)>;
using DeadlineEndpointResolver =
    std::function<ResolveResult(std::string_view service_name, RpcDeadline deadline)>;

} // namespace bridgerpc
