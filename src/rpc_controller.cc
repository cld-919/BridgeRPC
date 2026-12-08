#include "bridgerpc/rpc_controller.h"

#include <limits>
#include <utility>

namespace bridgerpc {

void RpcController::Reset()
{
    timeout_ = kDefaultTimeout;
    timed_out_ = false;
    failure_.reset();
    remote_error_code_.reset();
    on_completion_ = nullptr;
}

bool RpcController::Failed() const
{
    return failure_.has_value();
}

std::string RpcController::ErrorText() const
{
    return failure_.value_or(std::string{});
}

void RpcController::SetFailed(const std::string& reason)
{
    failure_ = reason;
    timed_out_ = false;
    remote_error_code_.reset();
}

bool RpcController::SetTimeout(std::chrono::milliseconds timeout)
{
    if (timeout.count() <= 0 || timeout.count() > std::numeric_limits<int>::max()) {
        return false;
    }
    timeout_ = timeout;
    return true;
}

std::chrono::milliseconds RpcController::Timeout() const
{
    return timeout_;
}

bool RpcController::TimedOut() const
{
    return timed_out_;
}

void RpcController::SetTimeoutFailure(const std::string& reason)
{
    SetFailed(reason);
    timed_out_ = true;
}

std::optional<protocol::RpcErrorCode> RpcController::RemoteErrorCode() const
{
    return remote_error_code_;
}

void RpcController::SetRemoteFailure(protocol::RpcErrorCode code, const std::string& reason)
{
    SetFailed(reason);
    remote_error_code_ = code;
}

void RpcController::StartCancel()
{
}

bool RpcController::IsCanceled() const
{
    return false;
}

void RpcController::NotifyOnCancel(google::protobuf::Closure* callback)
{
    on_completion_ = callback;
}

void RpcController::Finish()
{
    if (auto* callback = std::exchange(on_completion_, nullptr)) {
        // Protobuf also runs this observer on normal completion.
        callback->Run();
    }
}

} // namespace bridgerpc
