#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <muduo/net/Buffer.h>
#include <muduo/net/EventLoop.h>
#include <muduo/net/InetAddress.h>
#include <muduo/net/TcpConnection.h>
#include <muduo/net/TcpServer.h>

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
constexpr std::uint16_t kTruncatedReplyPort = 19307;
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
        return controller.RemoteErrorCode() == bridgerpc::protocol::RPC_ERROR_CODE_SERVICE_FAILED &&
               HasError(controller, "Remote error:") && response.payload() == binary;
    });
    stub.Echo(&controller, &request, &response, &rejected_done);
    Expect(rejected_done.calls == 1 && rejected_done.observed_expected_state,
           "remote service failure has a code and leaves the old response intact");

    controller.Reset();
    Expect(!controller.Failed() && !controller.RemoteErrorCode(), "reset clears the remote code");
    request.set_payload(std::string(bridgerpc::protocol::kMaxFramePayloadBytes, 'z'));
    stub.Echo(&controller, &request, &response, nullptr);
    Expect(HasError(controller, "Encode request:"), "requests over the frame limit fail locally");

    controller.Reset();
    bridgerpc::RpcChannel truncated_channel("127.0.0.1", kTruncatedReplyPort);
    EchoService::Stub truncated_stub(&truncated_channel);
    request.set_payload("hello");
    truncated_stub.Echo(&controller, &request, &response, nullptr);
    Expect(HasError(controller, "Receive response: peer closed before a complete frame") &&
               !controller.RemoteErrorCode() && response.payload() == binary,
           "incomplete response followed by EOF is a transport failure");

    CheckConnectionRefused();
}

void OnTruncatedResponder(const muduo::net::TcpConnectionPtr& connection,
                          muduo::net::Buffer* input, muduo::Timestamp)
{
    const auto frame = bridgerpc::protocol::DecodeFrame({input->peek(), input->readableBytes()});
    if (frame.status == bridgerpc::protocol::DecodeStatus::kNeedMoreData) {
        return;
    }

    input->retrieveAll();
    constexpr char reply[] = "\x00\x00\x00\x05\x02\x0a";
    connection->send(reply, sizeof reply - 1);
    connection->shutdown();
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

    const muduo::net::InetAddress truncated_address(kTruncatedReplyPort, true);
    muduo::net::TcpServer truncated_responder(&loop, truncated_address, "Truncated response test");
    truncated_responder.setMessageCallback(OnTruncatedResponder);
    truncated_responder.start();

    std::thread client([&loop] {
        CheckStubCalls();
        loop.queueInLoop([&loop] { loop.quit(); });
    });
    loop.loop();
    client.join();

    if (failures != 0) {
        return 1;
    }
    std::cout << "RpcChannel passed binary Echo, remote status, reset and truncated response checks.\n";
}
