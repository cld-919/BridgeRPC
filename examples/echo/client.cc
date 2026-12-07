#include <iostream>
#include <string_view>

#include "bridgerpc/client/rpc_channel.h"
#include "bridgerpc/rpc_controller.h"
#include "echo_demo.h"

#ifdef BRIDGERPC_WITH_ZOOKEEPER
#include "bridgerpc/discovery/zookeeper_registry.h"
#endif

namespace {

int RunEcho(bridgerpc::RpcChannel& channel, const char* message)
{
    bridgerpc::RpcController controller;
    bridgerpc::example::EchoService::Stub stub(&channel);
    bridgerpc::example::EchoRequest request;
    bridgerpc::example::EchoResponse response;
    request.set_payload(message);

    stub.Echo(&controller, &request, &response, nullptr);
    if (controller.Failed()) {
        std::cerr << "Echo failed: " << controller.ErrorText() << '\n';
        return 1;
    }

    std::cout << "Echo response: " << response.payload() << '\n';
    return 0;
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc != 3 && argc != 4) {
        std::cerr << "Usage: rpc_echo_client IPV4 PORT [MESSAGE]\n"
                  << "       rpc_echo_client --zk ENSEMBLE [MESSAGE]\n";
        return 2;
    }
    const char* message = argc == 4 ? argv[3] : "hello BridgeRPC";
    if (std::string_view(argv[1]) == "--zk") {
#ifdef BRIDGERPC_WITH_ZOOKEEPER
        bridgerpc::ZooKeeperRegistry registry(argv[2]);
        bridgerpc::RpcChannel channel([&registry](std::string_view service) {
            return registry.Resolve(service);
        });
        return RunEcho(channel, message);
#else
        std::cerr << "ZooKeeper support is disabled in this build.\n";
        return 2;
#endif
    }

    const auto port = bridgerpc::example::ParseEchoPort(argv[2]);
    if (!port) {
        std::cerr << "Expected a port from 1 to 65535.\n";
        return 2;
    }
    bridgerpc::RpcChannel channel(argv[1], *port);
    return RunEcho(channel, message);
}
