#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace bridgerpc::protocol {

inline constexpr std::size_t kFrameLengthBytes = 4;
inline constexpr std::size_t kMaxFramePayloadBytes = 1024 * 1024;

enum class FrameType : std::uint8_t {
    kRequest = 1,
    kResponse = 2,
    kError = 3,
};

enum class DecodeStatus {
    kNeedMoreData,
    kFrameReady,
    kInvalidLength,
    kInvalidType,
};

struct DecodedFrame {
    DecodeStatus status = DecodeStatus::kNeedMoreData;
    FrameType type = FrameType::kRequest;
    std::string_view payload;
    std::size_t bytes_consumed = 0;
};

// The big-endian length includes the type byte and excludes the length itself.
std::optional<std::string> EncodeFrame(FrameType type, std::string_view payload);

// Validates the complete four-byte prefix and returns its length, including the type byte.
std::optional<std::size_t> DecodeFrameLength(std::string_view prefix);

// Only a ready frame has a type, a payload, and a nonzero consumed count.
// The payload refers to input and must be used before input is modified.
DecodedFrame DecodeFrame(std::string_view input);

} // namespace bridgerpc::protocol
