#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <muduo/net/EventLoop.h>
#include <muduo/net/InetAddress.h>

#include "bridgerpc/client/rpc_channel.h"
#include "bridgerpc/protocol/frame_codec.h"
#include "bridgerpc/rpc_controller.h"
#include "bridgerpc/server/muduo_rpc_server.h"
#include "echo.pb.h"

namespace {

using bridgerpc::example::EchoRequest;
using bridgerpc::example::EchoResponse;
using bridgerpc::example::EchoService;

constexpr std::uint16_t kTestPort = 19305;
int failures = 0;

class TestEcho final : public EchoService {
public:
    void Echo(google::protobuf::RpcController* controller, const EchoRequest* request,
              EchoResponse* response, google::protobuf::Closure* done) override
    {
        if (request->payload() == "reject") {
            controller->SetFailed("test service rejected the call");
        } else {
            response->set_payload(request->payload());
        }
        done->Run();
    }
};

class CompletionObserver final : public google::protobuf::Closure {
public:
    explicit CompletionObserver(std::function<bool()> check) : check_(std::move(check)) {}

    void Run() override
    {
        ++calls;
        observed_expected_state = check_();
    }

    int calls = 0;
    bool observed_expected_state = false;

private:
    std::function<bool()> check_;
};

bool Expect(bool condition, const char* detail)
{
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << detail << '\n';
    }
    return condition;
}

bool HasError(const bridgerpc::RpcController& controller, const char* prefix)
{
    return controller.Failed() && controller.ErrorText().find(prefix) == 0;
}

void CheckConnectionRefused()
{
    // Reserve a loopback port without listening so the kernel refuses connects.
    const int reserved = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP);
    if (!Expect(reserved >= 0, "can reserve a local socket for the refused connection case")) {
        return;
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof address;
    if (Expect(::bind(reserved, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0 &&
               ::getsockname(reserved, reinterpret_cast<sockaddr*>(&address), &length) == 0,
               "can obtain the reserved loopback port")) {
        bridgerpc::RpcChannel channel("127.0.0.1", ntohs(address.sin_port));
        EchoService::Stub stub(&channel);
        bridgerpc::RpcController controller;
        EchoRequest request;
        EchoResponse response;
        stub.Echo(&controller, &request, &response, nullptr);
        Expect(HasError(controller, "Connect:"), "connection refusal appears in the controller");
    }
    ::close(reserved);
}

void CheckStubCalls()
{
    bridgerpc::RpcChannel channel("127.0.0.1", kTestPort);
    bridgerpc::RpcChannel invalid("localhost", kTestPort);
    EchoService::Stub stub(&channel);
    EchoService::Stub invalid_stub(&invalid);
    bridgerpc::RpcController controller;
    EchoRequest request;
    EchoResponse response;
    response.set_payload("previous");
    request.set_payload("hello");

    CompletionObserver invalid_done([&] {
        return HasError(controller, "Invalid endpoint:") && response.payload() == "previous";
    });
    invalid_stub.Echo(&controller, &request, &response, &invalid_done);
    Expect(invalid_done.calls == 1 && invalid_done.observed_expected_state,
           "invalid endpoint fails before dispatch and reports the failure to done");

    controller.Reset();
    Expect(!controller.Failed() && controller.ErrorText().empty(), "reset clears the prior failure");
    std::string binary(32 * 1024, 'x');
    binary[3] = '\0';
    request.set_payload(binary);
    CompletionObserver success_done([&] {
        return !controller.Failed() && response.payload() == binary;
    });
    stub.Echo(&controller, &request, &response, &success_done);
    Expect(success_done.calls == 1 && success_done.observed_expected_state,
           "stub returns the complete binary response before invoking done");

    controller.Reset();
    request.set_payload("reject");
    CompletionObserver rejected_done([&] {
        return HasError(controller, "Receive response:") && response.payload() == binary;
    });
    stub.Echo(&controller, &request, &response, &rejected_done);
    Expect(rejected_done.calls == 1 && rejected_done.observed_expected_state,
           "peer closure produces a receive failure and leaves the old response intact");

    controller.Reset();
    request.set_payload(std::string(bridgerpc::protocol::kMaxFramePayloadBytes, 'z'));
    stub.Echo(&controller, &request, &response, nullptr);
    Expect(HasError(controller, "Encode request:"), "requests over the frame limit fail locally");
    CheckConnectionRefused();
}

} // namespace

int main()
{
    muduo::net::EventLoop loop;
    const muduo::net::InetAddress address(kTestPort, true);
    bridgerpc::RpcProvider provider;
    if (!provider.RegisterService(std::make_unique<TestEcho>())) {
        return 1;
    }

    bridgerpc::MuduoRpcServer server(loop, address, std::move(provider));
    server.Start();

    std::thread client([&loop] {
        CheckStubCalls();
        loop.queueInLoop([&loop] { loop.quit(); });
    });
    loop.loop();
    client.join();

    if (failures != 0) {
        return 1;
    }
    std::cout << "RpcChannel passed 32 KiB binary Echo, completion, reset and transport error checks.\n";
}
