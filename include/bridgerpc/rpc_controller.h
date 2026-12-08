#pragma once

#include <chrono>
#include <optional>
#include <string>

#include <google/protobuf/service.h>

#include "rpc_envelope.pb.h"

namespace bridgerpc {

// Keep one controller per call. Reset it before reuse.
class RpcController final : public google::protobuf::RpcController {
public:
    static constexpr std::chrono::milliseconds kDefaultTimeout{3000};

    void Reset() override;
    bool Failed() const override;
    std::string ErrorText() const override;
    void SetFailed(const std::string& reason) override;

    // Accepts 1 through INT_MAX milliseconds. Reset restores the default.
    [[nodiscard]] bool SetTimeout(std::chrono::milliseconds timeout);
    [[nodiscard]] std::chrono::milliseconds Timeout() const;
    [[nodiscard]] bool TimedOut() const;

    // Present only for a failure reported by the remote server.
    [[nodiscard]] std::optional<protocol::RpcErrorCode> RemoteErrorCode() const;

    // Cancellation is advisory and the synchronous transport ignores it.
    void StartCancel() override;
    bool IsCanceled() const override;
    void NotifyOnCancel(google::protobuf::Closure* callback) override;

private:
    friend class RpcChannel;
    friend class RpcProvider;
    void SetTimeoutFailure(const std::string& reason);
    void SetRemoteFailure(protocol::RpcErrorCode code, const std::string& reason);
    void Finish();

    std::chrono::milliseconds timeout_ = kDefaultTimeout;
    bool timed_out_ = false;
    std::optional<std::string> failure_;
    std::optional<protocol::RpcErrorCode> remote_error_code_;
    google::protobuf::Closure* on_completion_ = nullptr;
};

} // namespace bridgerpc
