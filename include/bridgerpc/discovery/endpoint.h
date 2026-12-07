#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <variant>

namespace bridgerpc {

struct RpcEndpoint {
    std::string ipv4_address;
    std::uint16_t port = 0;
};

// An endpoint on success, or an explanation of why discovery failed.
using ResolveResult = std::variant<RpcEndpoint, std::string>;
using EndpointResolver = std::function<ResolveResult(std::string_view service_name)>;

} // namespace bridgerpc
