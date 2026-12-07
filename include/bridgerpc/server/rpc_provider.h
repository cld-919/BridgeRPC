#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <google/protobuf/service.h>

namespace bridgerpc {
namespace protocol {
class RpcRequest;
}

enum class DispatchStatus {
    kOk,
    kUnknownService,
    kUnknownMethod,
    kInvalidPayload,
    kServiceFailed,
    kCompletionMissing,
    kResponseSerializationFailed,
};

struct DispatchResult {
    DispatchStatus status;
    std::string payload;  // Serialized business response when status is kOk.
};

class RpcProvider {
public:
    RpcProvider() = default;
    RpcProvider(RpcProvider&&) = default;
    RpcProvider& operator=(RpcProvider&&) = default;

    // Takes ownership. Handlers must call done before returning and must not
    // retain any call arguments. Register and dispatch from one thread at a time.
    [[nodiscard]] bool RegisterService(std::unique_ptr<google::protobuf::Service> service);
    [[nodiscard]] DispatchResult Dispatch(const protocol::RpcRequest& request);
    [[nodiscard]] std::vector<std::string> ServiceNames() const;

private:
    std::unordered_map<std::string, std::unique_ptr<google::protobuf::Service>> services_;
};

} // namespace bridgerpc
