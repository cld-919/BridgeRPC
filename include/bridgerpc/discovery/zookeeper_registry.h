#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "bridgerpc/discovery/endpoint.h"

namespace bridgerpc {

class ZooKeeperRegistry {
public:
    explicit ZooKeeperRegistry(std::string ensemble);
    ~ZooKeeperRegistry();

    ZooKeeperRegistry(const ZooKeeperRegistry&) = delete;
    ZooKeeperRegistry& operator=(const ZooKeeperRegistry&) = delete;

    // Publishes the services under one endpoint. The registry keeps this
    // publication alive until destruction and restores it after session expiry.
    [[nodiscard]] std::optional<std::string> Publish(const std::vector<std::string>& services,
                                                      const RpcEndpoint& endpoint);

    // Reads ZooKeeper on each lookup. Returns the first live instance in name order.
    [[nodiscard]] ResolveResult Resolve(std::string_view service_name);

    // Bounds the wait. An in-flight ZooKeeper operation may finish in the worker
    // after the caller returns. Later lookups share the same single worker.
    [[nodiscard]] ResolveResult Resolve(std::string_view service_name, RpcDeadline deadline);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bridgerpc
