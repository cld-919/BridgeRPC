#pragma once

#include <cstdint>
#include <string>
#include <variant>

#include <google/protobuf/service.h>

#include "bridgerpc/discovery/endpoint.h"

namespace bridgerpc {

class RpcChannel final : public google::protobuf::RpcChannel {
public:
    RpcChannel(std::string ipv4_address, std::uint16_t port);
    // A legacy resolver runs inline. Prefer the deadline-aware overload for bounded discovery.
    explicit RpcChannel(EndpointResolver resolver);
    explicit RpcChannel(DeadlineEndpointResolver resolver);

    // One TCP connection per call. A non-null done runs inline after the
    // response or controller error is available.
    void CallMethod(const google::protobuf::MethodDescriptor* method,
                    google::protobuf::RpcController* controller,
                    const google::protobuf::Message* request,
                    google::protobuf::Message* response,
                    google::protobuf::Closure* done) override;

private:
    std::variant<RpcEndpoint, DeadlineEndpointResolver> destination_;
};

} // namespace bridgerpc
