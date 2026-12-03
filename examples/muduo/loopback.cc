#include <array>
#include <charconv>
#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include <muduo/net/Buffer.h>
#include <muduo/net/EventLoop.h>
#include <muduo/net/InetAddress.h>
#include <muduo/net/TcpClient.h>
#include <muduo/net/TcpConnection.h>
#include <muduo/net/TcpServer.h>

#include "bridgerpc/protocol/frame_codec.h"
#include "echo.pb.h"
#include "rpc_envelope.pb.h"

namespace {

using bridgerpc::example::EchoRequest;
using bridgerpc::example::EchoResponse;
using bridgerpc::protocol::DecodeFrame;
using bridgerpc::protocol::DecodeStatus;
using bridgerpc::protocol::EncodeFrame;
using bridgerpc::protocol::FrameType;
using bridgerpc::protocol::RpcRequest;
using bridgerpc::protocol::RpcResponse;
using muduo::net::Buffer;
using muduo::net::TcpConnectionPtr;

constexpr std::uint16_t kDefaultPort = 39303;
constexpr char kServiceName[] = "bridgerpc.example.EchoService";
constexpr char kMethodName[] = "Echo";
constexpr std::array<std::string_view, 2> kPayloads{
    "hello BridgeRPC",
    std::string_view{"A\0B", 3},
};

std::optional<std::uint16_t> ReadPort(int argc, char* argv[])
{
    if (argc == 1) {
        return kDefaultPort;
    }
    if (argc != 2) {
        return std::nullopt;
    }

    const std::string_view argument(argv[1]);
    unsigned int port = 0;
    const auto* end = argument.data() + argument.size();
    const auto parsed = std::from_chars(argument.data(), end, port);
    if (parsed.ec != std::errc{} || parsed.ptr != end ||
        port == 0 || port > std::numeric_limits<std::uint16_t>::max()) {
        return std::nullopt;
    }
    return static_cast<std::uint16_t>(port);
}

std::optional<std::string> BuildRequests()
{
    std::string bytes;
    for (const auto payload : kPayloads) {
        EchoRequest request;
        request.set_payload(payload.data(), payload.size());

        RpcRequest envelope;
        envelope.set_service_name(kServiceName);
        envelope.set_method_name(kMethodName);

        std::string body;
        if (!request.SerializeToString(envelope.mutable_payload()) ||
            !envelope.SerializeToString(&body)) {
            return std::nullopt;
        }
        const auto frame = EncodeFrame(FrameType::kRequest, body);
        if (!frame) {
            return std::nullopt;
        }
        bytes.append(*frame);
    }
    return bytes;
}

std::optional<std::string> BuildResponse(std::string_view input)
{
    RpcRequest envelope;
    EchoRequest request;
    if (!envelope.ParseFromArray(input.data(), static_cast<int>(input.size())) ||
        envelope.service_name() != kServiceName || envelope.method_name() != kMethodName ||
        !request.ParseFromString(envelope.payload())) {
        return std::nullopt;
    }

    EchoResponse response;
    response.set_payload(request.payload());
    RpcResponse reply;
    std::string body;
    if (!response.SerializeToString(reply.mutable_payload()) ||
        !reply.SerializeToString(&body)) {
        return std::nullopt;
    }
    return EncodeFrame(FrameType::kResponse, body);
}

void OnServerMessage(const TcpConnectionPtr& conn, Buffer* input, muduo::Timestamp)
{
    while (input->readableBytes() != 0) {
        const auto request = DecodeFrame({input->peek(), input->readableBytes()});
        if (request.status == DecodeStatus::kNeedMoreData) {
            return;
        }
        if (request.status != DecodeStatus::kFrameReady || request.type != FrameType::kRequest) {
            std::cerr << "Server received an invalid request frame.\n";
            conn->forceClose();
            return;
        }

        const auto response = BuildResponse(request.payload);
        if (!response) {
            std::cerr << "Server could not answer the Echo request.\n";
            conn->forceClose();
            return;
        }
        input->retrieve(request.bytes_consumed);
        conn->send(response->data(), static_cast<int>(response->size()));
    }
}

} // namespace

int main(int argc, char* argv[])
{
    const auto port = ReadPort(argc, argv);
    if (!port) {
        std::cerr << "Usage: muduo_loopback [port from 1 to 65535]\n";
        return 2;
    }

    const auto requests = BuildRequests();
    if (!requests) {
        std::cerr << "Could not build Echo request frames.\n";
        return 1;
    }

    std::size_t matched = 0;
    bool failed = false;
    const auto report_error = [&](const char* message) {
        if (!failed) {
            std::cerr << message << '\n';
        }
        failed = true;
    };

    muduo::net::EventLoop loop;
    const muduo::net::InetAddress address(*port, true);
    muduo::net::TcpServer server(&loop, address, "BridgeRPC server");
    muduo::net::TcpClient client(&loop, address, "BridgeRPC client");

    server.setMessageCallback(OnServerMessage);
    client.setConnectionCallback([&](const TcpConnectionPtr& conn) {
        if (conn->connected()) {
            conn->send(requests->data(), static_cast<int>(requests->size()));
            return;
        }
        if (matched != kPayloads.size()) {
            report_error("The connection closed before the Echo exchange completed.");
        }
        loop.quit();
    });
    client.setMessageCallback([&](const TcpConnectionPtr& conn, Buffer* input, muduo::Timestamp) {
        while (input->readableBytes() != 0) {
            if (matched == kPayloads.size()) {
                report_error("Received extra response bytes.");
                conn->forceClose();
                return;
            }
            const auto frame = DecodeFrame({input->peek(), input->readableBytes()});
            if (frame.status == DecodeStatus::kNeedMoreData) {
                return;
            }

            RpcResponse reply;
            EchoResponse response;
            if (frame.status != DecodeStatus::kFrameReady || frame.type != FrameType::kResponse ||
                !reply.ParseFromArray(frame.payload.data(), static_cast<int>(frame.payload.size())) ||
                !response.ParseFromString(reply.payload()) || response.payload() != kPayloads[matched]) {
                report_error("Received an invalid or unexpected Echo response.");
                conn->forceClose();
                return;
            }
            input->retrieve(frame.bytes_consumed);
            ++matched;
        }
        if (matched == kPayloads.size()) {
            conn->shutdown();
        }
    });

    const auto timeout = loop.runAfter(5.0, [&] {
        report_error("The TCP loopback demonstration timed out.");
        if (const auto conn = client.connection()) {
            conn->forceClose();
        } else {
            client.stop();
            // Let muduo remove the connector channel before stopping the event loop.
            loop.queueInLoop([&loop] { loop.queueInLoop([&loop] { loop.quit(); }); });
        }
    });

    server.start();
    client.connect();
    loop.loop();
    loop.cancel(timeout);
    if (failed || matched != kPayloads.size()) {
        return 1;
    }

    std::cout << "TCP Echo passed: " << matched << " responses on one connection, including binary data.\n";
}
