#include "bridgerpc/discovery/zookeeper_registry.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <iostream>
#include <limits>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>

#include <arpa/inet.h>
#include <zookeeper/zookeeper.h>

namespace bridgerpc {
namespace {

using namespace std::chrono_literals;

constexpr char kRoot[] = "/bridgerpc";
constexpr int kSessionTimeoutMs = 6000;
constexpr auto kConnectionWait = 3s;
constexpr auto kPublicationCheckInterval = 1s;

std::string KeeperError(const char* action, int status)
{
    return std::string(action) + ": " + zerror(status);
}

bool IsServiceName(std::string_view name)
{
    bool first = true;
    for (const char c : name) {
        if (c == '.' && !first) {
            first = true;
            continue;
        }
        const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
        if (!letter && (first || c < '0' || c > '9')) {
            return false;
        }
        first = false;
    }
    return !first;
}

std::string ServicePath(std::string_view service)
{
    return std::string(kRoot) + "/" + std::string(service);
}

std::optional<RpcEndpoint> ParseEndpoint(std::string_view text)
{
    const auto split = text.find(':');
    if (split == std::string_view::npos || text.find('\0') != std::string_view::npos) {
        return std::nullopt;
    }
    std::string ip(text.substr(0, split));
    in_addr address{};
    if (::inet_pton(AF_INET, ip.c_str(), &address) != 1) {
        return std::nullopt;
    }

    const auto port_text = text.substr(split + 1);
    const auto* end = port_text.data() + port_text.size();
    unsigned int port = 0;
    const auto parsed = std::from_chars(port_text.data(), end, port);
    if (parsed.ec != std::errc{} || parsed.ptr != end ||
        port == 0 || port > std::numeric_limits<std::uint16_t>::max()) {
        return std::nullopt;
    }
    return RpcEndpoint{std::move(ip), static_cast<std::uint16_t>(port)};
}

class Session {
public:
    explicit Session(const std::string& ensemble)
    {
        handle_ = zookeeper_init(ensemble.c_str(), Watch, kSessionTimeoutMs, nullptr, this, 0);
    }

    ~Session()
    {
        // The callback context remains alive while ZooKeeper closes and joins its threads.
        if (handle_) {
            zookeeper_close(handle_);
        }
    }

    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    zhandle_t* handle() const { return handle_; }

    bool expired()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return state_ == ZOO_EXPIRED_SESSION_STATE;
    }

    std::optional<std::string> WaitConnected()
    {
        if (!handle_) {
            return "Could not initialize a ZooKeeper session";
        }
        std::unique_lock<std::mutex> lock(mutex_);
        if (!changed_.wait_for(lock, kConnectionWait, [this] {
                return state_ == ZOO_CONNECTED_STATE || state_ == ZOO_EXPIRED_SESSION_STATE ||
                       state_ == ZOO_AUTH_FAILED_STATE;
            })) {
            return "Timed out waiting for the ZooKeeper session";
        }
        if (state_ == ZOO_EXPIRED_SESSION_STATE) {
            return "ZooKeeper session expired";
        }
        if (state_ == ZOO_AUTH_FAILED_STATE) {
            return "ZooKeeper session authentication failed";
        }
        return std::nullopt;
    }

private:
    static void Watch(zhandle_t*, int type, int state, const char*, void* context)
    {
        if (type != ZOO_SESSION_EVENT) {
            return;
        }
        auto& session = *static_cast<Session*>(context);
        {
            std::lock_guard<std::mutex> lock(session.mutex_);
            if (session.state_ == ZOO_EXPIRED_SESSION_STATE || session.state_ == ZOO_AUTH_FAILED_STATE) {
                return;
            }
            session.state_ = state;
        }
        session.changed_.notify_all();
    }

    std::mutex mutex_;
    std::condition_variable changed_;
    int state_ = ZOO_CONNECTING_STATE;
    zhandle_t* handle_ = nullptr;
};

std::optional<std::string> EnsurePersistent(zhandle_t* handle, const std::string& path)
{
    const int status = zoo_create(handle, path.c_str(), "", 0, &ZOO_OPEN_ACL_UNSAFE,
                                  ZOO_PERSISTENT, nullptr, 0);
    if (status == ZNODEEXISTS) {
        Stat stat{};
        const int lookup = zoo_exists(handle, path.c_str(), 0, &stat);
        if (lookup != ZOK) {
            return KeeperError("Check ZooKeeper service path", lookup);
        }
        if (stat.ephemeralOwner != 0) {
            return "ZooKeeper service path must be persistent: " + path;
        }
    } else if (status != ZOK) {
        return KeeperError("Create ZooKeeper service path", status);
    }
    return std::nullopt;
}

std::optional<std::string> CreateInstance(zhandle_t* handle, const std::string& path)
{
    const int status = zoo_create(handle, path.c_str(), "", 0, &ZOO_OPEN_ACL_UNSAFE,
                                  ZOO_EPHEMERAL, nullptr, 0);
    if (status == ZNODEEXISTS) {
        Stat stat{};
        const int lookup = zoo_exists(handle, path.c_str(), 0, &stat);
        if (lookup != ZOK) {
            return KeeperError("Check ZooKeeper instance owner", lookup);
        }
        const auto* id = zoo_client_id(handle);
        if (!id || stat.ephemeralOwner == 0 || stat.ephemeralOwner != id->client_id) {
            return "ZooKeeper instance already belongs to another owner: " + path;
        }
    } else if (status != ZOK) {
        return KeeperError("Publish ZooKeeper instance", status);
    }
    return std::nullopt;
}

struct Children {
    String_vector names{};

    ~Children()
    {
        if (names.data) {
            deallocate_String_vector(&names);
        }
    }
};

struct Publication {
    std::string service_path;
    std::string instance_path;
};

} // namespace

class ZooKeeperRegistry::Impl {
public:
    explicit Impl(std::string ensemble) : ensemble_(std::move(ensemble)) {}

    ~Impl()
    {
        if (lookup_worker_.joinable()) {
            {
                std::lock_guard<std::mutex> lock(lookup_mutex_);
                stop_lookup_ = true;
            }
            lookup_changed_.notify_all();
            lookup_worker_.join();
        }
        if (worker_.joinable()) {
            {
                std::lock_guard<std::mutex> lock(stop_mutex_);
                stopping_ = true;
            }
            stop_changed_.notify_all();
            worker_.join();
        }
    }

    std::optional<std::string> Publish(const std::vector<std::string>& services,
                                       const RpcEndpoint& endpoint)
    {
        std::lock_guard<std::mutex> lock(operations_mutex_);
        if (worker_.joinable()) {
            return "This ZooKeeper registry is already publishing an endpoint";
        }

        const std::string address = endpoint.ipv4_address + ":" + std::to_string(endpoint.port);
        if (!ParseEndpoint(address)) {
            return "Published endpoint must use numeric IPv4 and a nonzero port";
        }
        if (services.empty()) {
            return "There are no services to publish";
        }

        std::vector<Publication> publications;
        for (const auto& service : services) {
            if (!IsServiceName(service)) {
                return "Invalid Protobuf service name for ZooKeeper publication";
            }
            auto path = ServicePath(service);
            publications.push_back({path, path + "/" + address});
        }
        publications_ = std::move(publications);
        auto error = Refresh();
        if (!error) {
            try {
                worker_ = std::thread([this] { Maintain(); });
            } catch (const std::system_error& failure) {
                error = std::string("Could not start ZooKeeper publication worker: ") + failure.what();
            }
        }
        if (error) {
            publications_.clear();
            published_ = 0;
            session_.reset();
        }
        return error;
    }

    ResolveResult Resolve(std::string_view service)
    {
        if (!IsServiceName(service)) {
            return std::string("Invalid Protobuf service name for ZooKeeper discovery");
        }

        std::lock_guard<std::mutex> lock(operations_mutex_);
        if (auto error = Refresh()) {
            return std::move(*error);
        }

        const auto path = ServicePath(service);
        Children children;
        const int status = zoo_get_children(session_->handle(), path.c_str(), 0, &children.names);
        if (status != ZOK && status != ZNONODE) {
            return KeeperError("List ZooKeeper service instances", status);
        }

        std::vector<std::string> names;
        for (int i = 0; status == ZOK && i < children.names.count; ++i) {
            names.emplace_back(children.names.data[i]);
        }
        std::sort(names.begin(), names.end());
        for (const auto& name : names) {
            auto endpoint = ParseEndpoint(name);
            if (!endpoint) {
                continue;
            }
            const auto instance = path + "/" + name;
            Stat stat{};
            const int lookup = zoo_exists(session_->handle(), instance.c_str(), 0, &stat);
            if (lookup == ZNONODE) {
                continue;
            }
            if (lookup != ZOK) {
                return KeeperError("Check ZooKeeper service instance", lookup);
            }
            if (stat.ephemeralOwner != 0) {
                return std::move(*endpoint);
            }
        }
        return "No live instances for " + std::string(service);
    }

    ResolveResult Resolve(std::string_view service, RpcDeadline deadline)
    {
        std::unique_lock<std::mutex> lock(lookup_mutex_);
        if (!lookup_changed_.wait_until(lock, deadline, [this] { return !lookup_; }) ||
            RpcClock::now() >= deadline) {
            return ResolveTimeout{};
        }

        if (!lookup_worker_.joinable()) {
            try {
                lookup_worker_ = std::thread([this] { ProcessLookups(); });
            } catch (const std::system_error& error) {
                return std::string("Could not start ZooKeeper lookup worker: ") + error.what();
            }
        }

        const auto request = std::make_shared<Lookup>(Lookup{std::string(service), deadline, std::nullopt});
        lookup_ = request;
        lookup_changed_.notify_all();
        if (!lookup_changed_.wait_until(lock, deadline, [&request] { return request->result.has_value(); }) ||
            RpcClock::now() >= deadline) {
            return ResolveTimeout{};
        }
        return std::move(*request->result);
    }

private:
    struct Lookup {
        std::string service;
        RpcDeadline deadline;
        std::optional<ResolveResult> result;
    };

    void ProcessLookups()
    {
        std::unique_lock<std::mutex> lock(lookup_mutex_);
        for (;;) {
            lookup_changed_.wait(lock, [this] { return stop_lookup_ || lookup_; });
            if (stop_lookup_) {
                return;
            }

            const auto request = lookup_;
            ResolveResult result = ResolveTimeout{};
            if (RpcClock::now() < request->deadline) {
                // Only the worker enters the synchronous C client. A timed-out
                // caller can return while the worker retains the request and session.
                lock.unlock();
                try {
                    result = Resolve(request->service);
                } catch (const std::exception& error) {
                    result = std::string("ZooKeeper lookup failed: ") + error.what();
                }
                lock.lock();
            }

            request->result = std::move(result);
            lookup_.reset();
            lookup_changed_.notify_all();
        }
    }

    std::optional<std::string> Refresh()
    {
        if (ensemble_.empty() || ensemble_.find('\0') != std::string::npos) {
            return "ZooKeeper requires an ensemble address";
        }
        const bool expired = session_ && session_->expired();
        if (!session_ || !session_->handle() || expired) {
            if (expired && !publications_.empty()) {
                std::cerr << "ZooKeeper session expired; opening a new publication session.\n";
            }
            session_ = std::make_unique<Session>(ensemble_);
            published_ = 0;
        }
        if (auto error = session_->WaitConnected()) {
            return error;
        }
        if (published_ == publications_.size()) {
            return std::nullopt;
        }

        auto* handle = session_->handle();
        if (auto error = EnsurePersistent(handle, kRoot)) {
            return error;
        }
        while (published_ < publications_.size()) {
            const auto& publication = publications_[published_];
            if (auto error = EnsurePersistent(handle, publication.service_path)) {
                return error;
            }
            if (auto error = CreateInstance(handle, publication.instance_path)) {
                return error;
            }
            ++published_;
        }
        return std::nullopt;
    }

    void Maintain()
    {
        std::optional<std::string> previous_error;
        std::unique_lock<std::mutex> stop_lock(stop_mutex_);
        while (!stop_changed_.wait_for(stop_lock, kPublicationCheckInterval, [this] { return stopping_; })) {
            stop_lock.unlock();
            {
                std::lock_guard<std::mutex> lock(operations_mutex_);
                auto error = Refresh();
                if (error != previous_error) {
                    if (error) {
                        std::cerr << "ZooKeeper publication is waiting: " << *error << '\n';
                    } else {
                        std::cerr << "ZooKeeper publication restored.\n";
                    }
                }
                previous_error = std::move(error);
            }
            stop_lock.lock();
        }
    }

    std::string ensemble_;
    std::mutex operations_mutex_;
    std::unique_ptr<Session> session_;
    std::vector<Publication> publications_;
    std::size_t published_ = 0;
    std::mutex stop_mutex_;
    std::condition_variable stop_changed_;
    bool stopping_ = false;
    std::thread worker_;
    std::mutex lookup_mutex_;
    std::condition_variable lookup_changed_;
    std::shared_ptr<Lookup> lookup_;
    bool stop_lookup_ = false;
    std::thread lookup_worker_;
};

ZooKeeperRegistry::ZooKeeperRegistry(std::string ensemble)
    : impl_(std::make_unique<Impl>(std::move(ensemble)))
{
}

ZooKeeperRegistry::~ZooKeeperRegistry() = default;

std::optional<std::string> ZooKeeperRegistry::Publish(const std::vector<std::string>& services,
                                                       const RpcEndpoint& endpoint)
{
    return impl_->Publish(services, endpoint);
}

ResolveResult ZooKeeperRegistry::Resolve(std::string_view service_name)
{
    return impl_->Resolve(service_name);
}

ResolveResult ZooKeeperRegistry::Resolve(std::string_view service_name, RpcDeadline deadline)
{
    return impl_->Resolve(service_name, deadline);
}

} // namespace bridgerpc
