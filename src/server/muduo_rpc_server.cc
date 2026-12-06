#include "bridgerpc/server/muduo_rpc_server.h"

#include <iostream>
#include <optional>
#include <string>
#include <utility>

#include <google/protobuf/message_lite.h>
#include <muduo/net/Buffer.h>
#include <muduo/net/TcpConnection.h>

#include "bridgerpc/protocol/frame_codec.h"
#include "rpc_envelope.pb.h"

namespace bridgerpc {
namespace {

using protocol::DecodeStatus;
using protocol::FrameType;
using protocol::RpcErrorCode;

void CloseConnection(const muduo::net::TcpConnectionPtr& connection, const char* reason)
{
    std::cerr << "BridgeRPC server closed a connection: " << reason << '\n';
    connection->forceClose();
}

std::optional<std::string> EncodeMessage(FrameType type, const google::protobuf::MessageLite& message)
{
    std::string payload;
    if (!message.SerializeToString(&payload)) {
        return std::nullopt;
    }
    return protocol::EncodeFrame(type, payload);
}

std::optional<std::string> EncodeError(RpcErrorCode code)
{
    protocol::RpcError error;
    error.set_code(code);
    return EncodeMessage(FrameType::kError, error);
}

RpcErrorCode DispatchErrorCode(DispatchStatus status)
{
    switch (status) {
    case DispatchStatus::kUnknownService:
        return protocol::RPC_ERROR_CODE_UNKNOWN_SERVICE;
    case DispatchStatus::kUnknownMethod:
        return protocol::RPC_ERROR_CODE_UNKNOWN_METHOD;
    case DispatchStatus::kInvalidPayload:
        return protocol::RPC_ERROR_CODE_INVALID_PAYLOAD;
    case DispatchStatus::kServiceFailed:
        return protocol::RPC_ERROR_CODE_SERVICE_FAILED;
    default:
        return protocol::RPC_ERROR_CODE_INTERNAL;
    }
}

std::optional<std::string> EncodeReply(DispatchResult result)
{
    if (result.status != DispatchStatus::kOk) {
        return EncodeError(DispatchErrorCode(result.status));
    }

    protocol::RpcResponse response;
    response.set_payload(std::move(result.payload));
    if (response.ByteSizeLong() > protocol::kMaxFramePayloadBytes) {
        return EncodeError(protocol::RPC_ERROR_CODE_RESPONSE_TOO_LARGE);
    }
    if (auto wire = EncodeMessage(FrameType::kResponse, response)) {
        return wire;
    }
    return EncodeError(protocol::RPC_ERROR_CODE_INTERNAL);
}

} // namespace

MuduoRpcServer::MuduoRpcServer(muduo::net::EventLoop& loop, const muduo::net::InetAddress& address,
                               RpcProvider provider)
    : provider_(std::move(provider)), server_(&loop, address, "BridgeRPC server")
{
    server_.setMessageCallback(
        [this](const muduo::net::TcpConnectionPtr& connection, muduo::net::Buffer* input,
               muduo::Timestamp) { OnMessage(connection, *input); });
    server_.setConnectionCallback([](const muduo::net::TcpConnectionPtr& connection) {
        if (connection->disconnected()) {
            auto* input = connection->inputBuffer();
            if (input->readableBytes() != 0) {
                std::cerr << "BridgeRPC discarded an incomplete request on disconnect.\n";
                input->retrieveAll();
            }
        }
    });
}

void MuduoRpcServer::Start()
{
    server_.start();
}

void MuduoRpcServer::OnMessage(const muduo::net::TcpConnectionPtr& connection,
                               muduo::net::Buffer& input)
{
    while (connection->connected() && input.readableBytes() != 0) {
        const auto frame = protocol::DecodeFrame({input.peek(), input.readableBytes()});
        if (frame.status == DecodeStatus::kNeedMoreData) {
            return;
        }
        if (frame.status != DecodeStatus::kFrameReady || frame.type != FrameType::kRequest) {
            input.retrieveAll();
            CloseConnection(connection, "invalid request frame length or type");
            return;
        }

        protocol::RpcRequest request;
        const bool parsed =
            request.ParseFromArray(frame.payload.data(), static_cast<int>(frame.payload.size()));
        input.retrieve(frame.bytes_consumed);

        std::optional<std::string> reply;
        if (!parsed || request.service_name().empty() || request.method_name().empty()) {
            reply = EncodeError(protocol::RPC_ERROR_CODE_INVALID_ENVELOPE);
        } else {
            reply = EncodeReply(provider_.Dispatch(request));
        }
        if (!reply) {
            input.retrieveAll();
            CloseConnection(connection, "response frame could not be encoded");
            return;
        }
        connection->send(reply->data(), static_cast<int>(reply->size()));
    }
}

} // namespace bridgerpc
