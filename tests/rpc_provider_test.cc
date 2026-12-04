#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

#include <google/protobuf/descriptor.h>

#include "bridgerpc/server/rpc_provider.h"
#include "echo.pb.h"
#include "rpc_envelope.pb.h"

namespace {

using bridgerpc::DispatchResult;
using bridgerpc::DispatchStatus;
using bridgerpc::RpcProvider;
using bridgerpc::example::EchoRequest;
using bridgerpc::example::EchoResponse;
using bridgerpc::example::EchoService;
using bridgerpc::protocol::RpcRequest;

class CompletionObserver final : public google::protobuf::Closure {
public:
    void Run() override { ++notifications; }

    int notifications = 0;
};

struct CallCounts {
    int invocations = 0;
    CompletionObserver on_completion;
};

class TestEcho final : public EchoService {
public:
    TestEcho(std::string prefix, CallCounts& counts)
        : prefix_(std::move(prefix)), counts_(counts) {}

    void Echo(google::protobuf::RpcController* controller, const EchoRequest* request,
              EchoResponse* response, google::protobuf::Closure* done) override
    {
        ++counts_.invocations;
        controller->NotifyOnCancel(&counts_.on_completion);
        if (request->payload() == "reject") {
            controller->SetFailed("business rule rejected the request");
        } else if (request->payload() == "throw") {
            throw std::runtime_error("test service failed");
        } else if (request->payload() == "skip completion") {
            return;
        } else {
            response->set_payload(prefix_ + request->payload());
        }
        done->Run();
    }

private:
    std::string prefix_;
    CallCounts& counts_;
};

int failures = 0;

bool Expect(bool condition, const char* detail)
{
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << detail << '\n';
    }
    return condition;
}

RpcRequest MakeRequest(const std::string& payload)
{
    RpcRequest envelope;
    envelope.set_service_name(EchoService::descriptor()->full_name());
    envelope.set_method_name("Echo");

    EchoRequest request;
    request.set_payload(payload);
    Expect(request.SerializeToString(envelope.mutable_payload()), "test Echo request serializes");
    return envelope;
}

void CheckFailure(const DispatchResult& result, DispatchStatus expected, const char* detail)
{
    Expect(result.status == expected && result.payload.empty(), detail);
}

void CheckRegistrationAndRouting()
{
    CallCounts calls;
    CallCounts replacement_calls;
    RpcProvider provider;

    Expect(!provider.RegisterService(nullptr), "null service is rejected");
    Expect(provider.RegisterService(std::make_unique<TestEcho>("first:", calls)),
           "registers the generated Echo service");
    Expect(!provider.RegisterService(std::make_unique<TestEcho>("replacement:", replacement_calls)),
           "duplicate full service name is rejected");

    const std::string binary{"A\0B", 3};
    const auto result = provider.Dispatch(MakeRequest(binary));
    EchoResponse response;
    if (Expect(result.status == DispatchStatus::kOk, "registered Echo dispatch succeeds") &&
        Expect(response.ParseFromString(result.payload), "dispatch returns a typed Echo response")) {
        Expect(response.payload() == "first:" + binary, "original handler preserves binary payload");
    }

    auto request = MakeRequest("test");
    request.set_service_name("EchoService");
    CheckFailure(provider.Dispatch(request), DispatchStatus::kUnknownService,
                 "short service name does not match a fully qualified service");

    request.set_service_name(EchoService::descriptor()->full_name());
    request.set_method_name("Missing");
    CheckFailure(provider.Dispatch(request), DispatchStatus::kUnknownMethod,
                 "unknown method is reported separately");

    request.set_method_name("Echo");
    request.set_payload("\x0a\x02" "x", 3);
    CheckFailure(provider.Dispatch(request), DispatchStatus::kInvalidPayload,
                 "truncated Protobuf payload is rejected before invocation");

    Expect(calls.invocations == 1, "only a routable and parseable request calls the handler");
    Expect(calls.on_completion.notifications == 1, "completion observer runs once");
    Expect(replacement_calls.invocations == 0, "duplicate registration does not replace the handler");
}

void CheckServiceFailures()
{
    CallCounts calls;
    RpcProvider provider;
    Expect(provider.RegisterService(std::make_unique<TestEcho>("first:", calls)), "service is registered");

    CheckFailure(provider.Dispatch(MakeRequest("reject")), DispatchStatus::kServiceFailed,
                 "service controller failure produces no business response");
    CheckFailure(provider.Dispatch(MakeRequest("throw")), DispatchStatus::kServiceFailed,
                 "a handler exception fails the call");
    CheckFailure(provider.Dispatch(MakeRequest("skip completion")), DispatchStatus::kCompletionMissing,
                 "missing inline completion does not emit a response");
    Expect(provider.Dispatch(MakeRequest("ok")).status == DispatchStatus::kOk,
           "a valid dispatch still succeeds after handler failures");
    Expect(calls.on_completion.notifications == calls.invocations,
           "each invocation releases its completion observer");
}

} // namespace

int main()
{
    CheckRegistrationAndRouting();
    CheckServiceFailures();
    if (failures != 0) {
        return 1;
    }

    std::cout << "RpcProvider registration, method lookup, typed dispatch and failure cases passed.\n";
}
