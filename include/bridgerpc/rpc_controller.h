#pragma once

#include <optional>
#include <string>

#include <google/protobuf/service.h>

#include "rpc_envelope.pb.h"

namespace bridgerpc {

// Keep one controller per call. Reset it before reuse.
class RpcController final : public google::protobuf::RpcController {
public:
    void Reset() override;
    bool Failed() const override;
    std::string ErrorText() const override;
    void SetFailed(const std::string& reason) override;

    // Present only for a failure reported by the remote server.
    [[nodiscard]] std::optional<protocol::RpcErrorCode> RemoteErrorCode() const;

    // Cancellation is advisory and the synchronous transport ignores it.
    void StartCancel() override;
    bool IsCanceled() const override;
    void NotifyOnCancel(google::protobuf::Closure* callback) override;

private:
    friend class RpcChannel;
    friend class RpcProvider;
    void SetRemoteFailure(protocol::RpcErrorCode code, const std::string& reason);
    void Finish();

    std::optional<std::string> failure_;
    std::optional<protocol::RpcErrorCode> remote_error_code_;
    google::protobuf::Closure* on_completion_ = nullptr;
};

} // namespace bridgerpc
