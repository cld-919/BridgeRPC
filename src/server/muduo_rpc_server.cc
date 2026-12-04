#include "bridgerpc/server/muduo_rpc_server.h"

#include <iostream>
#include <string>
#include <utility>

#include <muduo/net/Buffer.h>
#include <muduo/net/TcpConnection.h>

#include "bridgerpc/protocol/frame_codec.h"
#include "rpc_envelope.pb.h"

namespace bridgerpc {
namespace {

using protocol::DecodeStatus;
using protocol::FrameType;

void CloseConnection(const muduo::net::TcpConnectionPtr& connection, const char* reason)
{
    std::cerr << "BridgeRPC server closed a connection: " << reason << '\n';
    connection->forceClose();
}

} // namespace

MuduoRpcServer::MuduoRpcServer(muduo::net::EventLoop& loop, const muduo::net::InetAddress& address,
                               RpcProvider provider)
    : provider_(std::move(provider)), server_(&loop, address, "BridgeRPC server")
{
    server_.setMessageCallback(
        [this](const muduo::net::TcpConnectionPtr& connection, muduo::net::Buffer* input,
               muduo::Timestamp) { OnMessage(connection, *input); });
}

void MuduoRpcServer::Start()
{
    server_.start();
}

void MuduoRpcServer::OnMessage(const muduo::net::TcpConnectionPtr& connection,
                               muduo::net::Buffer& input)
{
    while (input.readableBytes() != 0) {
        const auto frame = protocol::DecodeFrame({input.peek(), input.readableBytes()});
        if (frame.status == DecodeStatus::kNeedMoreData) {
            return;
        }
        if (frame.status != DecodeStatus::kFrameReady || frame.type != FrameType::kRequest) {
            CloseConnection(connection, "invalid request frame");
            return;
        }

        protocol::RpcRequest request;
        if (!request.ParseFromArray(frame.payload.data(), static_cast<int>(frame.payload.size()))) {
            CloseConnection(connection, "invalid request envelope");
            return;
        }
        input.retrieve(frame.bytes_consumed);

        auto result = provider_.Dispatch(request);
        if (result.status != DispatchStatus::kOk) {
            CloseConnection(connection, "request dispatch failed");
            return;
        }

        protocol::RpcResponse response;
        response.set_payload(std::move(result.payload));
        std::string payload;
        if (response.ByteSizeLong() > protocol::kMaxFramePayloadBytes ||
            !response.SerializeToString(&payload)) {
            CloseConnection(connection, "response exceeds the frame limit or cannot be serialized");
            return;
        }
        const auto wire = protocol::EncodeFrame(FrameType::kResponse, payload);
        if (!wire) {
            CloseConnection(connection, "invalid response frame");
            return;
        }
        connection->send(wire->data(), static_cast<int>(wire->size()));
    }
}

} // namespace bridgerpc
