#include "bridgerpc/rpc_controller.h"

#include <utility>

namespace bridgerpc {

void RpcController::Reset()
{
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
    remote_error_code_.reset();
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
