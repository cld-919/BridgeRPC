#pragma once

#include <muduo/net/TcpServer.h>

#include "bridgerpc/server/rpc_provider.h"

namespace bridgerpc {

class MuduoRpcServer {
public:
    // Owns the configured provider. Its services run on the supplied event loop.
    MuduoRpcServer(muduo::net::EventLoop& loop, const muduo::net::InetAddress& address,
                   RpcProvider provider);

    void Start();

private:
    void OnMessage(const muduo::net::TcpConnectionPtr& connection, muduo::net::Buffer& input);

    RpcProvider provider_;
    muduo::net::TcpServer server_;
};

} // namespace bridgerpc
