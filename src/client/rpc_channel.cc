#include "bridgerpc/client/rpc_channel.h"

#include <array>
#include <cerrno>
#include <memory>
#include <optional>
#include <string_view>
#include <system_error>
#include <utility>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <google/protobuf/descriptor.h>
#include <google/protobuf/message.h>

#include "bridgerpc/protocol/frame_codec.h"
#include "rpc_envelope.pb.h"

namespace bridgerpc {
namespace {

using protocol::DecodeStatus;
using protocol::FrameType;

class Socket {
public:
    explicit Socket(int fd) : fd_(fd) {}
    ~Socket()
    {
        if (fd_ >= 0) {
            ::close(fd_);
        }
    }

    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    int fd() const { return fd_; }

private:
    int fd_;
};

std::string SocketError(const char* operation, int code)
{
    return std::string(operation) + ": " + std::generic_category().message(code);
}

std::optional<std::string> WriteRequest(int fd, std::string_view wire)
{
    while (!wire.empty()) {
        const auto count = ::send(fd, wire.data(), wire.size(), MSG_NOSIGNAL);
        if (count > 0) {
            wire.remove_prefix(static_cast<std::size_t>(count));
        } else if (count == 0) {
            return "Send request: socket made no progress";
        } else if (errno != EINTR) {
            return SocketError("Send request", errno);
        }
    }
    return std::nullopt;
}

std::optional<std::string> DecodeResponse(std::string_view payload,
                                          google::protobuf::Message& response)
{
    protocol::RpcResponse envelope;
    if (!envelope.ParseFromArray(payload.data(), static_cast<int>(payload.size()))) {
        return "Decode response: invalid RPC envelope";
    }

    std::unique_ptr<google::protobuf::Message> decoded(response.New());
    if (!decoded->ParseFromString(envelope.payload())) {
        return "Decode response: invalid Protobuf payload";
    }
    response.CopyFrom(*decoded);
    return std::nullopt;
}

std::optional<std::string> ReadResponse(int fd, google::protobuf::Message& response)
{
    std::array<char, 8192> chunk;
    std::string wire;
    for (;;) {
        const auto count = ::recv(fd, chunk.data(), chunk.size(), 0);
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            return SocketError("Receive response", errno);
        }
        if (count == 0) {
            return "Receive response: peer closed before a complete frame";
        }

        wire.append(chunk.data(), static_cast<std::size_t>(count));
        const auto frame = protocol::DecodeFrame(wire);
        if (frame.status == DecodeStatus::kNeedMoreData) {
            continue;
        }
        if (frame.status != DecodeStatus::kFrameReady || frame.type != FrameType::kResponse) {
            return "Receive response: invalid response frame";
        }
        return DecodeResponse(frame.payload, response);
    }
}

std::optional<std::string> Invoke(const std::string& ipv4_address, std::uint16_t port,
                                  const google::protobuf::MethodDescriptor* method,
                                  const google::protobuf::Message* request,
                                  google::protobuf::Message* response)
{
    if (!method || !request || !response ||
        request->GetDescriptor() != method->input_type() ||
        response->GetDescriptor() != method->output_type()) {
        return "Invalid call: request and response must match the method descriptor";
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    if (port == 0 || ipv4_address.find('\0') != std::string::npos ||
        ::inet_pton(AF_INET, ipv4_address.c_str(), &address.sin_addr) != 1) {
        return "Invalid endpoint: expected a numeric IPv4 address and a nonzero port";
    }

    if (request->ByteSizeLong() > protocol::kMaxFramePayloadBytes) {
        return "Encode request: request exceeds the frame limit";
    }

    protocol::RpcRequest envelope;
    envelope.set_service_name(method->service()->full_name());
    envelope.set_method_name(method->name());
    if (!request->SerializeToString(envelope.mutable_payload())) {
        return "Encode request: could not serialize the Protobuf request";
    }
    if (envelope.ByteSizeLong() > protocol::kMaxFramePayloadBytes) {
        return "Encode request: request exceeds the frame limit";
    }

    std::string payload;
    if (!envelope.SerializeToString(&payload)) {
        return "Encode request: could not serialize the RPC envelope";
    }
    const auto wire = protocol::EncodeFrame(FrameType::kRequest, payload);
    if (!wire) {
        return "Encode request: invalid request frame";
    }

    const Socket socket(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP));
    if (socket.fd() < 0) {
        return SocketError("Create socket", errno);
    }
    if (::connect(socket.fd(), reinterpret_cast<const sockaddr*>(&address), sizeof address) < 0) {
        return SocketError("Connect", errno);
    }
    if (auto error = WriteRequest(socket.fd(), *wire)) {
        return error;
    }
    return ReadResponse(socket.fd(), *response);
}

} // namespace

RpcChannel::RpcChannel(std::string ipv4_address, std::uint16_t port)
    : ipv4_address_(std::move(ipv4_address)), port_(port)
{
}

void RpcChannel::CallMethod(const google::protobuf::MethodDescriptor* method,
                            google::protobuf::RpcController* controller,
                            const google::protobuf::Message* request,
                            google::protobuf::Message* response,
                            google::protobuf::Closure* done)
{
    const auto error = Invoke(ipv4_address_, port_, method, request, response);
    if (error && controller) {
        controller->SetFailed(*error);
    }
    if (done) {
        done->Run();
    }
}

} // namespace bridgerpc
