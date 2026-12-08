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
#include "bridgerpc/rpc_controller.h"
#include "rpc_envelope.pb.h"
#include "tcp_transport.h"

namespace bridgerpc {
namespace {

using protocol::FrameType;

struct CallFailure {
    std::string text;
    std::optional<protocol::RpcErrorCode> remote_code = std::nullopt;
    bool timed_out = false;
};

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

CallFailure SocketError(const char* operation, int code)
{
    return {std::string(operation) + ": " + std::generic_category().message(code)};
}

CallFailure DeadlineExceeded(const char* operation)
{
    return {std::string(operation) + ": RPC deadline exceeded", std::nullopt, true};
}

std::optional<CallFailure> CheckIo(detail::IoResult result, const char* operation,
                                   const char* closed_reason)
{
    switch (result.status) {
    case detail::IoStatus::kOk:
        return std::nullopt;
    case detail::IoStatus::kTimeout:
        return DeadlineExceeded(operation);
    case detail::IoStatus::kClosed:
        return CallFailure{closed_reason};
    case detail::IoStatus::kError:
        return SocketError(operation, result.error);
    }
    return CallFailure{"Unexpected socket status"};
}

std::optional<CallFailure> DecodeResponse(std::string_view payload,
                                          google::protobuf::Message& response, RpcDeadline deadline)
{
    protocol::RpcResponse envelope;
    if (!envelope.ParseFromArray(payload.data(), static_cast<int>(payload.size()))) {
        return CallFailure{"Decode response: invalid RPC envelope"};
    }

    std::unique_ptr<google::protobuf::Message> decoded(response.New());
    if (!decoded->ParseFromString(envelope.payload())) {
        return CallFailure{"Decode response: invalid Protobuf payload"};
    }
    if (RpcClock::now() >= deadline) {
        return DeadlineExceeded("Decode response");
    }
    response.CopyFrom(*decoded);
    return std::nullopt;
}

std::optional<CallFailure> DecodeRemoteError(std::string_view payload)
{
    protocol::RpcError error;
    if (!error.ParseFromArray(payload.data(), static_cast<int>(payload.size())) ||
        error.code() == protocol::RPC_ERROR_CODE_UNSPECIFIED ||
        !protocol::RpcErrorCode_IsValid(error.code())) {
        return CallFailure{"Decode response: invalid RPC error"};
    }

    const auto code = error.code();
    return CallFailure{"Remote error: " + protocol::RpcErrorCode_Name(code), code};
}

std::optional<CallFailure> ReadResponseBytes(int fd, char* data, std::size_t size,
                                             RpcDeadline deadline)
{
    return CheckIo(detail::ReadExactly(fd, data, size, deadline), "Receive response",
                   "Receive response: peer closed before a complete frame");
}

std::optional<CallFailure> ReadResponse(int fd, google::protobuf::Message& response,
                                        RpcDeadline deadline)
{
    std::array<char, protocol::kFrameLengthBytes> prefix;
    if (auto error = ReadResponseBytes(fd, prefix.data(), prefix.size(), deadline)) {
        return error;
    }
    const auto body_size = protocol::DecodeFrameLength({prefix.data(), prefix.size()});
    if (!body_size) {
        return CallFailure{"Receive response: invalid frame length"};
    }

    char type_byte;
    if (auto error = ReadResponseBytes(fd, &type_byte, sizeof type_byte, deadline)) {
        return error;
    }
    const auto type = static_cast<FrameType>(static_cast<std::uint8_t>(type_byte));
    if (type != FrameType::kResponse && type != FrameType::kError) {
        return CallFailure{"Receive response: invalid frame type"};
    }

    std::string payload(*body_size - sizeof type_byte, '\0');
    if (auto error = ReadResponseBytes(fd, payload.data(), payload.size(), deadline)) {
        return error;
    }
    if (RpcClock::now() >= deadline) {
        return DeadlineExceeded("Receive response");
    }
    if (type == FrameType::kError) {
        return DecodeRemoteError(payload);
    }
    return DecodeResponse(payload, response, deadline);
}

std::optional<CallFailure> Invoke(const std::variant<RpcEndpoint, DeadlineEndpointResolver>& destination,
                                  const google::protobuf::MethodDescriptor* method,
                                  const google::protobuf::Message* request,
                                  google::protobuf::Message* response, RpcDeadline deadline)
{
    if (!method || !request || !response ||
        request->GetDescriptor() != method->input_type() ||
        response->GetDescriptor() != method->output_type()) {
        return CallFailure{"Invalid call: request and response must match the method descriptor"};
    }

    ResolveResult resolved;
    const auto* endpoint = std::get_if<RpcEndpoint>(&destination);
    if (!endpoint) {
        const auto& resolver = std::get<DeadlineEndpointResolver>(destination);
        if (!resolver) {
            return CallFailure{"Resolve service: no endpoint resolver is configured"};
        }
        if (RpcClock::now() >= deadline) {
            return DeadlineExceeded("Resolve service");
        }
        resolved = resolver(method->service()->full_name(), deadline);
        if (std::holds_alternative<ResolveTimeout>(resolved) || RpcClock::now() >= deadline) {
            return DeadlineExceeded("Resolve service");
        }
        if (const auto* error = std::get_if<std::string>(&resolved)) {
            return CallFailure{"Resolve service: " + *error};
        }
        endpoint = &std::get<RpcEndpoint>(resolved);
    }

    const auto& [ipv4_address, port] = *endpoint;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    if (port == 0 || ipv4_address.find('\0') != std::string::npos ||
        ::inet_pton(AF_INET, ipv4_address.c_str(), &address.sin_addr) != 1) {
        return CallFailure{"Invalid endpoint: expected a numeric IPv4 address and a nonzero port"};
    }

    if (request->ByteSizeLong() > protocol::kMaxFramePayloadBytes) {
        return CallFailure{"Encode request: request exceeds the frame limit"};
    }

    protocol::RpcRequest envelope;
    envelope.set_service_name(method->service()->full_name());
    envelope.set_method_name(method->name());
    if (!request->SerializeToString(envelope.mutable_payload())) {
        return CallFailure{"Encode request: could not serialize the Protobuf request"};
    }
    if (envelope.ByteSizeLong() > protocol::kMaxFramePayloadBytes) {
        return CallFailure{"Encode request: request exceeds the frame limit"};
    }

    std::string payload;
    if (!envelope.SerializeToString(&payload)) {
        return CallFailure{"Encode request: could not serialize the RPC envelope"};
    }
    const auto wire = protocol::EncodeFrame(FrameType::kRequest, payload);
    if (!wire) {
        return CallFailure{"Encode request: invalid request frame"};
    }

    if (RpcClock::now() >= deadline) {
        return DeadlineExceeded("Encode request");
    }
    const Socket socket(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, IPPROTO_TCP));
    if (socket.fd() < 0) {
        return SocketError("Create socket", errno);
    }
    if (auto error = CheckIo(detail::Connect(socket.fd(), address, deadline), "Connect",
                             "Connect: peer closed the connection")) {
        return error;
    }
    if (auto error = CheckIo(detail::WriteAll(socket.fd(), *wire, deadline), "Send request",
                             "Send request: socket made no progress")) {
        return error;
    }
    return ReadResponse(socket.fd(), *response, deadline);
}

} // namespace

RpcChannel::RpcChannel(std::string ipv4_address, std::uint16_t port)
    : destination_(RpcEndpoint{std::move(ipv4_address), port})
{
}

RpcChannel::RpcChannel(EndpointResolver resolver)
    : RpcChannel(DeadlineEndpointResolver{
          [resolve = std::move(resolver)](std::string_view service, RpcDeadline) -> ResolveResult {
              if (!resolve) {
                  return std::string("no endpoint resolver is configured");
              }
              return resolve(service);
          }})
{
}

RpcChannel::RpcChannel(DeadlineEndpointResolver resolver) : destination_(std::move(resolver))
{
}

void RpcChannel::CallMethod(const google::protobuf::MethodDescriptor* method,
                            google::protobuf::RpcController* controller,
                            const google::protobuf::Message* request,
                            google::protobuf::Message* response,
                            google::protobuf::Closure* done)
{
    const auto started = RpcClock::now();
    auto* bridge_controller = dynamic_cast<bridgerpc::RpcController*>(controller);
    const auto timeout = bridge_controller ? bridge_controller->Timeout()
                                           : bridgerpc::RpcController::kDefaultTimeout;
    const auto error = Invoke(destination_, method, request, response, started + timeout);
    if (error && controller) {
        if (bridge_controller && error->remote_code) {
            bridge_controller->SetRemoteFailure(*error->remote_code, error->text);
        } else if (bridge_controller && error->timed_out) {
            bridge_controller->SetTimeoutFailure(error->text);
        } else {
            controller->SetFailed(error->text);
        }
    }
    if (done) {
        done->Run();
    }
}

} // namespace bridgerpc
