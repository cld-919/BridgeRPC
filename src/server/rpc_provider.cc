#include "bridgerpc/server/rpc_provider.h"

#include <utility>

#include <google/protobuf/descriptor.h>
#include <google/protobuf/message.h>

#include "rpc_envelope.pb.h"

namespace bridgerpc {
namespace {

class InlineCompletion final : public google::protobuf::Closure {
public:
    void Run() override { complete_ = true; }
    bool complete() const { return complete_; }

private:
    bool complete_ = false;
};

class ServerController final : public google::protobuf::RpcController {
public:
    void Reset() override
    {
        failed_ = false;
        error_.clear();
    }

    bool Failed() const override { return failed_; }
    std::string ErrorText() const override { return error_; }

    // This server does not receive cancellation while a handler runs inline.
    void StartCancel() override {}
    bool IsCanceled() const override { return false; }

    void SetFailed(const std::string& reason) override
    {
        failed_ = true;
        error_ = reason;
    }

    void NotifyOnCancel(google::protobuf::Closure* callback) override
    {
        on_completion_ = callback;
    }

    void Finish()
    {
        if (auto* callback = std::exchange(on_completion_, nullptr)) {
            // Protobuf also runs a cancellation observer on normal completion.
            callback->Run();
        }
    }

private:
    bool failed_ = false;
    std::string error_;
    google::protobuf::Closure* on_completion_ = nullptr;
};

} // namespace

bool RpcProvider::RegisterService(std::unique_ptr<google::protobuf::Service> service)
{
    if (!service) {
        return false;
    }
    const auto* descriptor = service->GetDescriptor();
    if (descriptor == nullptr) {
        return false;
    }
    return services_.try_emplace(descriptor->full_name(), std::move(service)).second;
}

DispatchResult RpcProvider::Dispatch(const protocol::RpcRequest& request)
{
    const auto found = services_.find(request.service_name());
    if (found == services_.end()) {
        return {DispatchStatus::kUnknownService, {}};
    }

    auto& service = *found->second;
    const auto* method = service.GetDescriptor()->FindMethodByName(request.method_name());
    if (method == nullptr) {
        return {DispatchStatus::kUnknownMethod, {}};
    }

    std::unique_ptr<google::protobuf::Message> input(service.GetRequestPrototype(method).New());
    if (!input->ParseFromString(request.payload())) {
        return {DispatchStatus::kInvalidPayload, {}};
    }
    std::unique_ptr<google::protobuf::Message> output(service.GetResponsePrototype(method).New());

    InlineCompletion done;
    ServerController controller;
    bool threw = false;
    try {
        service.CallMethod(method, &controller, input.get(), output.get(), &done);
    } catch (...) {
        threw = true;
    }

    try {
        controller.Finish();
    } catch (...) {
        threw = true;
    }
    if (threw || controller.Failed()) {
        return {DispatchStatus::kServiceFailed, {}};
    }
    if (!done.complete()) {
        return {DispatchStatus::kCompletionMissing, {}};
    }

    DispatchResult result{DispatchStatus::kOk, {}};
    if (!output->SerializeToString(&result.payload)) {
        return {DispatchStatus::kResponseSerializationFailed, {}};
    }
    return result;
}

} // namespace bridgerpc
