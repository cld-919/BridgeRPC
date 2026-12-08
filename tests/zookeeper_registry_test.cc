#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include "bridgerpc/discovery/zookeeper_registry.h"

namespace {

using namespace std::chrono_literals;
using bridgerpc::RpcEndpoint;
using bridgerpc::ZooKeeperRegistry;

int failures = 0;

void Expect(bool condition, const char* description)
{
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << description << '\n';
    }
}

bool Published(ZooKeeperRegistry& registry, const std::string& service, std::uint16_t port)
{
    if (const auto error = registry.Publish({service}, {"127.0.0.1", port})) {
        std::cerr << "Publication failed: " << *error << '\n';
        return false;
    }
    return true;
}

bool ResolvesTo(ZooKeeperRegistry& observer, const std::string& service, std::uint16_t port)
{
    const auto found = observer.Resolve(service);
    const auto* endpoint = std::get_if<RpcEndpoint>(&found);
    return endpoint && endpoint->ipv4_address == "127.0.0.1" && endpoint->port == port;
}

bool NoLiveInstances(ZooKeeperRegistry& observer, const std::string& service)
{
    const auto result = observer.Resolve(service);
    const auto* error = std::get_if<std::string>(&result);
    return error && *error == "No live instances for " + service;
}

template <typename Predicate>
bool WaitFor(Predicate predicate)
{
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    do {
        if (predicate()) {
            return true;
        }
        std::this_thread::sleep_for(50ms);
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
}

void CheckLookupDeadline()
{
    // Listen without replying to the ZooKeeper session handshake.
    const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP);
    if (fd < 0) {
        Expect(false, "open loopback listener for a stalled ZooKeeper session");
        return;
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof address;
    const bool listening =
        ::bind(fd, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0 &&
        ::listen(fd, 1) == 0 &&
        ::getsockname(fd, reinterpret_cast<sockaddr*>(&address), &length) == 0;
    Expect(listening, "start the stalled loopback peer");
    if (listening) {
        ZooKeeperRegistry stalled("127.0.0.1:" + std::to_string(ntohs(address.sin_port)));
        constexpr auto budget = 150ms;
        const auto started = bridgerpc::RpcClock::now();
        const auto result = stalled.Resolve("bridgerpc.tests.StalledLookup", started + budget);
        const auto elapsed = bridgerpc::RpcClock::now() - started;
        Expect(std::holds_alternative<bridgerpc::ResolveTimeout>(result) &&
                   elapsed >= budget - 20ms && elapsed < 1s,
               "the caller stops waiting for a ZooKeeper handshake at its deadline");
    }
    ::close(fd);
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc != 2) {
        std::cerr << "Usage: zookeeper_registry_test ENSEMBLE\n";
        return 2;
    }
    const std::string ensemble(argv[1]);
    const std::string service = "bridgerpc.tests.Registry" + std::to_string(::getpid());
    ZooKeeperRegistry observer(ensemble);
    Expect(NoLiveInstances(observer, service), "unregistered service has no live endpoint");

    {
        ZooKeeperRegistry secondary(ensemble);
        Expect(Published(secondary, service, 19312), "publish the second endpoint");
        {
            ZooKeeperRegistry primary(ensemble);
            Expect(Published(primary, service, 19311), "publish the first endpoint in another session");
            Expect(ResolvesTo(observer, service, 19311), "instances are resolved in name order");

            ZooKeeperRegistry duplicate(ensemble);
            const auto collision = duplicate.Publish({service}, {"127.0.0.1", 19311});
            Expect(collision && collision->find("another owner") != std::string::npos,
                   "another session cannot take over a registered endpoint");
            Expect(ResolvesTo(observer, service, 19311), "duplicate attempt preserves the original instance");
        }
        Expect(WaitFor([&] { return ResolvesTo(observer, service, 19312); }),
               "closing one session removes only its own instance");
    }
    Expect(WaitFor([&] { return NoLiveInstances(observer, service); }),
           "the last instance disappears when its session closes");


    CheckLookupDeadline();
    if (failures != 0) {
        return 1;
    }
    std::cout << "ZooKeeper registration, multiple instances, ownership and session close passed.\n"
              << "ZooKeeper discovery deadline passed with a stalled session handshake.\n";
}
