#include <array>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include <arpa/inet.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "bridgerpc/client/rpc_channel.h"
#include "bridgerpc/protocol/frame_codec.h"
#include "bridgerpc/rpc_controller.h"
#include "client/tcp_transport.h"
#include "echo.pb.h"
#include "rpc_envelope.pb.h"

namespace {

using namespace std::chrono_literals;
using bridgerpc::RpcClock;
using bridgerpc::detail::IoStatus;

int failures = 0;

bool Expect(bool condition, const char* description)
{
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << description << '\n';
    }
    return condition;
}

class Fd {
public:
    explicit Fd(int fd) : fd_(fd) {}
    ~Fd()
    {
        if (fd_ >= 0) {
            ::close(fd_);
        }
    }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;

    int get() const { return fd_; }

private:
    int fd_;
};

int NewSocket()
{
    return ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, IPPROTO_TCP);
}

bool BindLoopback(int fd, int backlog, sockaddr_in& address)
{
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof address;
    return fd >= 0 && ::bind(fd, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0 &&
           ::listen(fd, backlog) == 0 &&
           ::getsockname(fd, reinterpret_cast<sockaddr*>(&address), &length) == 0;
}

bool WithinBudgetWindow(RpcClock::duration elapsed, std::chrono::milliseconds budget)
{
    return elapsed >= budget - 20ms && elapsed < budget + 1s;
}

void CheckPendingConnect()
{
    const Fd listener(NewSocket());
    sockaddr_in address{};
    if (!Expect(BindLoopback(listener.get(), 0, address), "bind a loopback listener with a small queue")) {
        return;
    }
    const Fd queued(NewSocket());
    const Fd waiting(NewSocket());
    if (!Expect(queued.get() >= 0 && waiting.get() >= 0, "create client sockets") ||
        !Expect(bridgerpc::detail::Connect(queued.get(), address, RpcClock::now() + 2s).status ==
                    IoStatus::kOk,
                "fill the listener's only pending connection slot")) {
        return;
    }

    constexpr auto budget = 160ms;
    const auto started = RpcClock::now();
    const auto result = bridgerpc::detail::Connect(waiting.get(), address, started + budget);
    Expect(result.status == IoStatus::kTimeout && WithinBudgetWindow(RpcClock::now() - started, budget),
           "pending TCP connect stops at the deadline");
}

void CheckStalledWrite()
{
    int raw[2];
    if (!Expect(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, raw) == 0,
                "create a socket pair for a blocked write")) {
        return;
    }
    const Fd writer(raw[0]);
    const Fd unread_peer(raw[1]);
    const int small_buffer = 4096;
    if (!Expect(::setsockopt(writer.get(), SOL_SOCKET, SO_SNDBUF, &small_buffer, sizeof small_buffer) == 0,
                "set a small send buffer")) {
        return;
    }

    constexpr auto budget = 150ms;
    const std::string request(128 * 1024, 'x');
    const auto started = RpcClock::now();
    const auto result = bridgerpc::detail::WriteAll(writer.get(), request, started + budget);
    Expect(result.status == IoStatus::kTimeout && WithinBudgetWindow(RpcClock::now() - started, budget),
           "partial writes cannot extend the deadline");
}

bool ReadRequest(int fd)
{
    namespace protocol = bridgerpc::protocol;
    const auto deadline = RpcClock::now() + 2s;
    std::array<char, protocol::kFrameLengthBytes> prefix;
    if (bridgerpc::detail::ReadExactly(fd, prefix.data(), prefix.size(), deadline).status != IoStatus::kOk) {
        return false;
    }
    const auto size = protocol::DecodeFrameLength({prefix.data(), prefix.size()});
    if (!size) {
        return false;
    }
    std::string body(*size, '\0');
    return bridgerpc::detail::ReadExactly(fd, body.data(), body.size(), deadline).status == IoStatus::kOk;
}

std::string MakeReply()
{
    namespace protocol = bridgerpc::protocol;
    bridgerpc::example::EchoResponse response;
    response.set_payload("late response");
    protocol::RpcResponse envelope;
    response.SerializeToString(envelope.mutable_payload());
    return protocol::EncodeFrame(protocol::FrameType::kResponse, envelope.SerializeAsString()).value();
}

bool ServeOne(int listener, bool fragmented)
{
    pollfd ready{listener, POLLIN, 0};
    if (::poll(&ready, 1, 3000) <= 0) {
        return false;
    }
    const Fd peer(::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK));
    if (peer.get() < 0 || !ReadRequest(peer.get())) {
        return false;
    }
    if (!fragmented) {
        std::this_thread::sleep_for(320ms);
        return true;
    }

    const std::string reply = MakeReply();
    const std::string_view wire(reply);
    std::this_thread::sleep_for(70ms);
    const auto first = bridgerpc::detail::WriteAll(peer.get(), wire.substr(0, 2), RpcClock::now() + 1s);
    std::this_thread::sleep_for(100ms);
    const auto second = bridgerpc::detail::WriteAll(peer.get(), wire.substr(2, 4), RpcClock::now() + 1s);
    std::this_thread::sleep_for(280ms);
    bridgerpc::detail::WriteAll(peer.get(), wire.substr(6), RpcClock::now() + 1s);
    return first.status == IoStatus::kOk && second.status == IoStatus::kOk;
}

class Completion final : public google::protobuf::Closure {
public:
    explicit Completion(const bridgerpc::RpcController& controller) : controller_(controller) {}

    void Run() override
    {
        ++calls;
        saw_deadline = controller_.Failed() && controller_.TimedOut();
    }

    int calls = 0;
    bool saw_deadline = false;

private:
    const bridgerpc::RpcController& controller_;
};

void CheckResponseDeadline(bool fragmented)
{
    const Fd listener(NewSocket());
    sockaddr_in address{};
    if (!Expect(BindLoopback(listener.get(), 1, address), "bind the response fixture on loopback")) {
        return;
    }

    bool peer_completed = false;
    std::thread peer([&] { peer_completed = ServeOne(listener.get(), fragmented); });
    const auto port = ntohs(address.sin_port);
    bridgerpc::RpcChannel fixed("127.0.0.1", port);
    bridgerpc::RpcChannel discovered([port](std::string_view, bridgerpc::RpcDeadline)
                                        -> bridgerpc::ResolveResult {
        std::this_thread::sleep_for(250ms);
        return bridgerpc::RpcEndpoint{"127.0.0.1", port};
    });

    bridgerpc::RpcController controller;
    Expect(!controller.SetTimeout(0ms), "zero timeout is rejected");
    const auto budget = fragmented ? 600ms : 150ms;
    Expect(controller.SetTimeout(budget), "set the call's time budget");
    auto& channel = fragmented ? discovered : fixed;
    bridgerpc::example::EchoService::Stub stub(&channel);
    bridgerpc::example::EchoRequest request;
    bridgerpc::example::EchoResponse response;
    response.set_payload("previous");
    Completion completion(controller);

    const auto started = RpcClock::now();
    stub.Echo(&controller, &request, &response, &completion);
    const auto elapsed = RpcClock::now() - started;
    peer.join();

    Expect(peer_completed, "fixture accepted the call and emitted its scheduled partial replies");
    Expect(completion.calls == 1 && completion.saw_deadline && !controller.RemoteErrorCode() &&
               controller.ErrorText() == "Receive response: RPC deadline exceeded" &&
               response.payload() == "previous" && WithinBudgetWindow(elapsed, budget),
           fragmented ? "discovery and partial response reads share a single deadline"
                      : "a silent peer times out and the completion callback sees the error");
    controller.Reset();
    Expect(!controller.Failed() && !controller.TimedOut() &&
               controller.Timeout() == bridgerpc::RpcController::kDefaultTimeout,
           "reset clears the timeout status and restores default configuration");
}

} // namespace

int main()
{
    CheckPendingConnect();
    CheckStalledWrite();
    CheckResponseDeadline(false);
    CheckResponseDeadline(true);
    if (failures != 0) {
        return 1;
    }
    std::cout << "RPC deadline passed pending connect, stalled write, silent read and shared discovery/read checks.\n";
}
