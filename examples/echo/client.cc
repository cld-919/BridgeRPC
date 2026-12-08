#include <charconv>
#include <chrono>
#include <iostream>
#include <string_view>
#include <system_error>

#include "bridgerpc/client/rpc_channel.h"
#include "bridgerpc/rpc_controller.h"
#include "echo_demo.h"

#ifdef BRIDGERPC_WITH_ZOOKEEPER
#include "bridgerpc/discovery/zookeeper_registry.h"
#endif

namespace {

void PrintUsage()
{
    std::cerr << "Usage: rpc_echo_client [--timeout-ms N] IPV4 PORT [MESSAGE]\n"
              << "       rpc_echo_client [--timeout-ms N] --zk ENSEMBLE [MESSAGE]\n";
}

int RunEcho(bridgerpc::RpcChannel& channel, bridgerpc::RpcController& controller, const char* message)
{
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
    bridgerpc::RpcController controller;
    int first = 1;
    if (argc > first && std::string_view(argv[first]) == "--timeout-ms") {
        if (argc <= first + 1) {
            PrintUsage();
            return 2;
        }
        const std::string_view value(argv[first + 1]);
        const auto* end = value.data() + value.size();
        int milliseconds = 0;
        const auto parsed = std::from_chars(value.data(), end, milliseconds);
        if (parsed.ec != std::errc{} || parsed.ptr != end ||
            !controller.SetTimeout(std::chrono::milliseconds(milliseconds))) {
            std::cerr << "Expected a positive timeout in milliseconds within the int range.\n";
            return 2;
        }
        first += 2;
    }

    const int remaining = argc - first;
    if (remaining != 2 && remaining != 3) {
        PrintUsage();
        return 2;
    }
    const char* message = remaining == 3 ? argv[first + 2] : "hello BridgeRPC";
    if (std::string_view(argv[first]) == "--zk") {
#ifdef BRIDGERPC_WITH_ZOOKEEPER
        bridgerpc::ZooKeeperRegistry registry(argv[first + 1]);
        bridgerpc::RpcChannel channel([&registry](std::string_view service, bridgerpc::RpcDeadline deadline) {
            return registry.Resolve(service, deadline);
        });
        return RunEcho(channel, controller, message);
#else
        std::cerr << "ZooKeeper support is disabled in this build.\n";
        return 2;
#endif
    }

    const auto port = bridgerpc::example::ParseEchoPort(argv[first + 1]);
    if (!port) {
        std::cerr << "Expected a port from 1 to 65535.\n";
        return 2;
    }
    bridgerpc::RpcChannel channel(argv[first], *port);
    return RunEcho(channel, controller, message);
}
