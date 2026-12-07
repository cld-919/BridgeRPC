#include <chrono>
#include <iostream>
#include <string>
#include <thread>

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

    if (failures != 0) {
        return 1;
    }
    std::cout << "ZooKeeper registration, multiple instances, ownership and session close passed.\n";
}
