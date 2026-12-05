#pragma once

#include <charconv>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>
#include <system_error>

#include "echo.pb.h"

namespace bridgerpc::example {

inline constexpr std::uint16_t kDefaultEchoPort = 39303;

inline std::optional<std::uint16_t> ParseEchoPort(std::string_view argument)
{
    unsigned int port = 0;
    const auto* end = argument.data() + argument.size();
    const auto parsed = std::from_chars(argument.data(), end, port);
    if (parsed.ec != std::errc{} || parsed.ptr != end ||
        port == 0 || port > std::numeric_limits<std::uint16_t>::max()) {
        return std::nullopt;
    }
    return static_cast<std::uint16_t>(port);
}

inline std::optional<std::uint16_t> ReadEchoListenPort(int argc, char* argv[])
{
    if (argc == 1) {
        return kDefaultEchoPort;
    }
    if (argc == 2) {
        return ParseEchoPort(argv[1]);
    }
    return std::nullopt;
}

class EchoServiceImpl final : public EchoService {
public:
    void Echo(google::protobuf::RpcController*, const EchoRequest* request,
              EchoResponse* response, google::protobuf::Closure* done) override
    {
        response->set_payload(request->payload());
        done->Run();
    }
};

} // namespace bridgerpc::example
