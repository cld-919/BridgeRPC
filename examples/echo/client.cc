#include <iostream>

#include "bridgerpc/client/rpc_channel.h"
#include "bridgerpc/rpc_controller.h"
#include "echo_demo.h"

int main(int argc, char* argv[])
{
    if (argc != 3 && argc != 4) {
        std::cerr << "Usage: rpc_echo_client IPV4 PORT [MESSAGE]\n";
        return 2;
    }
    const auto port = bridgerpc::example::ParseEchoPort(argv[2]);
    if (!port) {
        std::cerr << "Expected a port from 1 to 65535.\n";
        return 2;
    }

    bridgerpc::RpcChannel channel(argv[1], *port);
    bridgerpc::RpcController controller;
    bridgerpc::example::EchoService::Stub stub(&channel);
    bridgerpc::example::EchoRequest request;
    bridgerpc::example::EchoResponse response;
    request.set_payload(argc == 4 ? argv[3] : "hello BridgeRPC");

    stub.Echo(&controller, &request, &response, nullptr);
    if (controller.Failed()) {
        std::cerr << "Echo failed: " << controller.ErrorText() << '\n';
        return 1;
    }

    std::cout << "Echo response: " << response.payload() << '\n';
}
