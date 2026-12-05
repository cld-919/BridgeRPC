#pragma once

#include <cstdint>
#include <string>

#include <google/protobuf/service.h>

namespace bridgerpc {

class RpcChannel final : public google::protobuf::RpcChannel {
public:
    RpcChannel(std::string ipv4_address, std::uint16_t port);

    // One TCP connection per call. A non-null done runs inline after the
    // response or controller error is available.
    void CallMethod(const google::protobuf::MethodDescriptor* method,
                    google::protobuf::RpcController* controller,
                    const google::protobuf::Message* request,
                    google::protobuf::Message* response,
                    google::protobuf::Closure* done) override;

private:
    std::string ipv4_address_;
    std::uint16_t port_;
};

} // namespace bridgerpc
