#include "bridgerpc/server/rpc_provider.h"

#include <utility>

#include <google/protobuf/descriptor.h>
#include <google/protobuf/message.h>

#include "bridgerpc/rpc_controller.h"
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
    RpcController controller;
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

std::vector<std::string> RpcProvider::ServiceNames() const
{
    std::vector<std::string> names;
    names.reserve(services_.size());
    for (const auto& entry : services_) {
        names.push_back(entry.first);
    }
    return names;
}

} // namespace bridgerpc
