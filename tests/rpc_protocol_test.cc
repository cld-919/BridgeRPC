#include <array>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include <arpa/inet.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <muduo/net/EventLoop.h>
#include <muduo/net/InetAddress.h>

#include "bridgerpc/protocol/frame_codec.h"
#include "bridgerpc/server/muduo_rpc_server.h"
#include "echo.pb.h"
#include "rpc_envelope.pb.h"

namespace {

using namespace bridgerpc::protocol;
using bridgerpc::example::EchoRequest;
using bridgerpc::example::EchoResponse;
using bridgerpc::example::EchoService;

constexpr std::uint16_t kPort = 19308;
constexpr char kEchoService[] = "bridgerpc.example.EchoService";
constexpr std::string_view kInvalidProtobuf{"\x0a\x02" "x", 3};
int failures = 0;

bool Expect(bool condition, const char* description)
{
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << description << '\n';
    }
    return condition;
}

class TestEcho final : public EchoService {
public:
    explicit TestEcho(std::atomic<int>& calls) : calls_(calls) {}

    void Echo(google::protobuf::RpcController*, const EchoRequest* request,
              EchoResponse* response, google::protobuf::Closure* done) override
    {
        ++calls_;
        if (request->payload() == "oversized reply") {
            response->set_payload(std::string(kMaxFramePayloadBytes, 'x'));
        } else {
            response->set_payload(request->payload());
        }
        done->Run();
    }

private:
    std::atomic<int>& calls_;
};

class LoopbackSocket {
public:
    LoopbackSocket() : fd_(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP))
    {
        if (fd_ < 0) {
            return;
        }

        const timeval receive_timeout{2, 0};
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(kPort);
        if (::setsockopt(fd_, SOL_SOCKET, SO_RCVTIMEO, &receive_timeout, sizeof receive_timeout) < 0 ||
            ::connect(fd_, reinterpret_cast<const sockaddr*>(&address), sizeof address) < 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }

    ~LoopbackSocket()
    {
        if (fd_ >= 0) {
            ::close(fd_);
        }
    }

    LoopbackSocket(const LoopbackSocket&) = delete;
    LoopbackSocket& operator=(const LoopbackSocket&) = delete;

    bool connected() const { return fd_ >= 0; }

    bool Write(std::string_view bytes) const
    {
        while (!bytes.empty()) {
            const auto count = ::send(fd_, bytes.data(), bytes.size(), MSG_NOSIGNAL);
            if (count < 0 && errno == EINTR) {
                continue;
            }
            if (count <= 0) {
                return false;
            }
            bytes.remove_prefix(static_cast<std::size_t>(count));
        }
        return true;
    }

    bool Read(char* data, std::size_t size) const
    {
        while (size != 0) {
            const auto count = ::recv(fd_, data, size, 0);
            if (count < 0 && errno == EINTR) {
                continue;
            }
            if (count <= 0) {
                return false;
            }
            data += count;
            size -= static_cast<std::size_t>(count);
        }
        return true;
    }

    bool NoResponseYet() const
    {
        pollfd watch{fd_, POLLIN, 0};
        return ::poll(&watch, 1, 40) == 0;
    }

    bool CloseWrite() const { return ::shutdown(fd_, SHUT_WR) == 0; }

    bool ReadClosed() const
    {
        char byte;
        const auto count = ::recv(fd_, &byte, sizeof byte, 0);
        return count == 0 || (count < 0 && errno == ECONNRESET);
    }

private:
    int fd_;
};

std::string RequestFrame(std::string_view payload, const char* service, const char* method)
{
    RpcRequest request;
    request.set_service_name(service);
    request.set_method_name(method);
    request.set_payload(payload.data(), payload.size());
    return EncodeFrame(FrameType::kRequest, request.SerializeAsString()).value();
}

std::string EchoFrame(std::string_view value, const char* service = kEchoService,
                      const char* method = "Echo")
{
    EchoRequest request;
    request.set_payload(value.data(), value.size());
    return RequestFrame(request.SerializeAsString(), service, method);
}

struct Reply {
    FrameType type;
    std::string payload;
};

std::optional<Reply> ReadReply(const LoopbackSocket& socket)
{
    std::array<char, kFrameLengthBytes> prefix;
    if (!socket.Read(prefix.data(), prefix.size())) {
        return std::nullopt;
    }
    const auto length = DecodeFrameLength({prefix.data(), prefix.size()});
    if (!length) {
        return std::nullopt;
    }

    std::string wire(prefix.data(), prefix.size());
    wire.resize(prefix.size() + *length);
    if (!socket.Read(wire.data() + prefix.size(), *length)) {
        return std::nullopt;
    }

    const auto decoded = DecodeFrame(wire);
    if (decoded.status != DecodeStatus::kFrameReady) {
        return std::nullopt;
    }
    return Reply{decoded.type, std::string(decoded.payload)};
}

void ExpectEcho(const LoopbackSocket& socket, std::string_view payload)
{
    const auto reply = ReadReply(socket);
    RpcResponse envelope;
    EchoResponse response;
    Expect(reply && reply->type == FrameType::kResponse &&
               envelope.ParseFromString(reply->payload) &&
               response.ParseFromString(envelope.payload()) && response.payload() == payload,
           "success response has the expected ordered Echo payload");
}

void ExpectError(const LoopbackSocket& socket, RpcErrorCode expected, const char* description)
{
    const auto reply = ReadReply(socket);
    RpcError error;
    Expect(reply && reply->type == FrameType::kError &&
               error.ParseFromString(reply->payload) && error.code() == expected, description);
}

void CheckPartialAndBatchedRequests()
{
    const LoopbackSocket socket;
    if (!Expect(socket.connected(), "connect to the local test server")) {
        return;
    }

    const std::string_view first_value{"first\0reply", 11};
    const std::string first = EchoFrame(first_value);
    if (!Expect(socket.Write(std::string_view(first).substr(0, 2)), "send a partial length prefix")) {
        return;
    }
    Expect(socket.NoResponseYet(), "a partial prefix yields no response");
    if (!Expect(socket.Write(std::string_view(first).substr(2, 5)), "send the rest of the header and a partial payload")) {
        return;
    }
    Expect(socket.NoResponseYet(), "a partial payload yields no response");

    std::string batch = first.substr(7);
    batch += EncodeFrame(FrameType::kRequest, kInvalidProtobuf).value();
    batch += EchoFrame("ignored", "missing.Service");
    batch += EchoFrame("ignored", kEchoService, "Missing");
    batch += RequestFrame(kInvalidProtobuf, kEchoService, "Echo");
    batch += EchoFrame("oversized reply");
    batch += EchoFrame("last");
    if (!Expect(socket.Write(batch), "send the remaining bytes and several frames together")) {
        return;
    }

    ExpectEcho(socket, first_value);
    ExpectError(socket, RPC_ERROR_CODE_INVALID_ENVELOPE, "bad Protobuf envelope gets an error");
    ExpectError(socket, RPC_ERROR_CODE_UNKNOWN_SERVICE, "unknown service gets its own error");
    ExpectError(socket, RPC_ERROR_CODE_UNKNOWN_METHOD, "unknown method gets its own error");
    ExpectError(socket, RPC_ERROR_CODE_INVALID_PAYLOAD, "bad business payload gets an error");
    ExpectError(socket, RPC_ERROR_CODE_RESPONSE_TOO_LARGE, "oversized response gets an error");
    ExpectEcho(socket, "last");
}

void CheckInvalidFrameAndDisconnect(const std::atomic<int>& calls)
{
    {
        const LoopbackSocket socket;
        constexpr std::string_view oversized_prefix{"\x00\x10\x00\x02", 4};
        if (Expect(socket.connected() && socket.Write(oversized_prefix), "send only an over-limit prefix")) {
            Expect(socket.ReadClosed(), "server closes an over-limit frame immediately");
        }
    }

    {
        const LoopbackSocket socket;
        const auto response = EncodeFrame(FrameType::kResponse, {}).value();
        if (Expect(socket.connected() && socket.Write(response), "send a response to the server")) {
            Expect(socket.ReadClosed(), "server closes a frame sent in the wrong direction");
        }
    }

    {
        const LoopbackSocket socket;
        const auto incomplete = EchoFrame("incomplete").substr(0, 7);
        if (Expect(socket.connected() && socket.Write(incomplete) && socket.CloseWrite(),
                   "finish the stream with an incomplete request")) {
            Expect(socket.ReadClosed(), "incomplete request ends without any response");
        }
    }

    Expect(calls.load() == 3, "partial and invalid requests never dispatch");
    const LoopbackSocket fresh;
    if (Expect(fresh.connected() && fresh.Write(EchoFrame("new connection")),
               "open a new connection after the invalid streams")) {
        ExpectEcho(fresh, "new connection");
        Expect(calls.load() == 4, "the next connection dispatches normally");
    }
}

} // namespace

int main()
{
    std::atomic<int> calls{0};
    muduo::net::EventLoop loop;
    const muduo::net::InetAddress address(kPort, true);
    bridgerpc::RpcProvider provider;
    if (!provider.RegisterService(std::make_unique<TestEcho>(calls))) {
        return 1;
    }

    bridgerpc::MuduoRpcServer server(loop, address, std::move(provider));
    server.Start();
    std::thread client([&] {
        CheckPartialAndBatchedRequests();
        CheckInvalidFrameAndDisconnect(calls);
        loop.queueInLoop([&loop] { loop.quit(); });
    });
    loop.loop();
    client.join();

    if (failures != 0) {
        return 1;
    }
    std::cout << "RPC framing, ordered error replies, size limits and disconnect recovery passed.\n";
}
