#pragma once

#include <optional>
#include <string>

#include <google/protobuf/service.h>

namespace bridgerpc {

// Keep one controller per call. Reset it before reuse.
class RpcController final : public google::protobuf::RpcController {
public:
    void Reset() override;
    bool Failed() const override;
    std::string ErrorText() const override;
    void SetFailed(const std::string& reason) override;

    // Cancellation is advisory and the synchronous transport ignores it.
    void StartCancel() override;
    bool IsCanceled() const override;
    void NotifyOnCancel(google::protobuf::Closure* callback) override;

private:
    friend class RpcProvider;
    void Finish();

    std::optional<std::string> failure_;
    google::protobuf::Closure* on_completion_ = nullptr;
};

} // namespace bridgerpc
