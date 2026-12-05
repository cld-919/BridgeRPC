#include <iostream>
#include <memory>
#include <utility>

#include <muduo/net/EventLoop.h>
#include <muduo/net/InetAddress.h>

#include "bridgerpc/server/muduo_rpc_server.h"
#include "echo_demo.h"

int main(int argc, char* argv[])
{
    const auto port = bridgerpc::example::ReadEchoListenPort(argc, argv);
    if (!port) {
        std::cerr << "Usage: rpc_echo_server [port from 1 to 65535]\n";
        return 2;
    }

    bridgerpc::RpcProvider provider;
    if (!provider.RegisterService(std::make_unique<bridgerpc::example::EchoServiceImpl>())) {
        std::cerr << "Could not register the Echo service.\n";
        return 1;
    }

    muduo::net::EventLoop loop;
    const muduo::net::InetAddress address(*port, true);
    bridgerpc::MuduoRpcServer server(loop, address, std::move(provider));
    server.Start();
    std::cout << "Echo server listening at " << address.toIpPort() << std::endl;
    loop.loop();
}
