#include <iostream>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#include <signal.h>
#include <sys/signalfd.h>
#include <unistd.h>

#include <muduo/base/Logging.h>
#include <muduo/net/Channel.h>
#include <muduo/net/EventLoop.h>
#include <muduo/net/InetAddress.h>

#include "bridgerpc/server/muduo_rpc_server.h"
#include "echo_demo.h"

#ifdef BRIDGERPC_WITH_ZOOKEEPER
#include "bridgerpc/discovery/zookeeper_registry.h"
#endif

namespace {

int OpenStopSignal()
{
    sigset_t mask;
    ::sigemptyset(&mask);
    ::sigaddset(&mask, SIGINT);
    ::sigaddset(&mask, SIGTERM);
    if (::sigprocmask(SIG_BLOCK, &mask, nullptr) < 0) {
        return -1;
    }
    return ::signalfd(-1, &mask, SFD_NONBLOCK | SFD_CLOEXEC);
}

} // namespace

int main(int argc, char* argv[])
{
    int first = 1;
    const bool quiet = argc > first && std::string_view(argv[first]) == "--quiet";
    if (quiet) {
        ++first;
    }
    const bool use_zookeeper = argc > first && std::string_view(argv[first]) == "--zk";
    const int port_index = first + (use_zookeeper ? 2 : 0);
    if (argc < port_index || argc > port_index + 1) {
        std::cerr << "Usage: rpc_echo_server [--quiet] [PORT]\n"
                  << "       rpc_echo_server [--quiet] --zk ENSEMBLE [PORT]\n";
        return 2;
    }
    const auto port = argc == port_index + 1
                          ? bridgerpc::example::ParseEchoPort(argv[port_index])
                          : std::optional{bridgerpc::example::kDefaultEchoPort};
    if (!port) {
        std::cerr << "Expected a port from 1 to 65535.\n";
        return 2;
    }

#ifndef BRIDGERPC_WITH_ZOOKEEPER
    if (use_zookeeper) {
        std::cerr << "ZooKeeper support is disabled in this build.\n";
        return 2;
    }
#endif

    bridgerpc::RpcProvider provider;
    if (!provider.RegisterService(std::make_unique<bridgerpc::example::EchoServiceImpl>())) {
        std::cerr << "Could not register the Echo service.\n";
        return 1;
    }
    const int stop_fd = OpenStopSignal();
    if (stop_fd < 0) {
        std::cerr << "Could not listen for stop signals.\n";
        return 1;
    }

#ifdef BRIDGERPC_WITH_ZOOKEEPER
    const auto services = provider.ServiceNames();
#endif
    if (quiet) {
        muduo::Logger::setLogLevel(muduo::Logger::WARN);
    }
    muduo::net::EventLoop loop;
    const muduo::net::InetAddress address(*port, true);
    bridgerpc::MuduoRpcServer server(loop, address, std::move(provider));
    server.Start();

#ifdef BRIDGERPC_WITH_ZOOKEEPER
    std::optional<bridgerpc::ZooKeeperRegistry> registry;
    if (use_zookeeper) {
        registry.emplace(argv[first + 1]);
        if (const auto error = registry->Publish(services, {"127.0.0.1", *port})) {
            std::cerr << "Echo registration failed: " << *error << '\n';
            ::close(stop_fd);
            return 1;
        }
    }
#endif

    muduo::net::Channel stop_signal(&loop, stop_fd);
    stop_signal.setReadCallback([&](muduo::Timestamp) {
        signalfd_siginfo info{};
        if (::read(stop_fd, &info, sizeof info) == static_cast<ssize_t>(sizeof info)) {
            loop.quit();
        }
    });
    stop_signal.enableReading();
    std::cout << "Echo server listening at " << address.toIpPort() << std::endl;
    loop.loop();
    stop_signal.disableAll();
    stop_signal.remove();
    ::close(stop_fd);
}
