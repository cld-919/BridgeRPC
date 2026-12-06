#include "bridgerpc/protocol/frame_codec.h"

namespace bridgerpc::protocol {
namespace {

constexpr std::size_t kTypeBytes = 1;
constexpr std::size_t kHeaderBytes = kFrameLengthBytes + kTypeBytes;

bool IsKnownType(FrameType type)
{
    return type == FrameType::kRequest || type == FrameType::kResponse || type == FrameType::kError;
}

} // namespace

std::optional<std::string> EncodeFrame(FrameType type, std::string_view payload)
{
    if (!IsKnownType(type) || payload.size() > kMaxFramePayloadBytes) {
        return std::nullopt;
    }

    const auto body_size = static_cast<std::uint32_t>(kTypeBytes + payload.size());
    const std::uint8_t header[kHeaderBytes] = {
        static_cast<std::uint8_t>(body_size >> 24),
        static_cast<std::uint8_t>(body_size >> 16),
        static_cast<std::uint8_t>(body_size >> 8),
        static_cast<std::uint8_t>(body_size),
        static_cast<std::uint8_t>(type),
    };

    std::string wire;
    wire.reserve(kHeaderBytes + payload.size());
    wire.append(reinterpret_cast<const char*>(header), sizeof header);
    wire.append(payload);
    return wire;
}

std::optional<std::size_t> DecodeFrameLength(std::string_view prefix)
{
    if (prefix.size() < kFrameLengthBytes) {
        return std::nullopt;
    }

    std::uint32_t body_size = 0;
    for (std::size_t i = 0; i < kFrameLengthBytes; ++i) {
        body_size = (body_size << 8) | static_cast<unsigned char>(prefix[i]);
    }
    if (body_size < kTypeBytes || body_size > kTypeBytes + kMaxFramePayloadBytes) {
        return std::nullopt;
    }
    return body_size;
}

DecodedFrame DecodeFrame(std::string_view input)
{
    if (input.size() < kFrameLengthBytes) {
        return {};
    }
    const auto body_size = DecodeFrameLength(input);
    if (!body_size) {
        return {DecodeStatus::kInvalidLength, FrameType::kRequest, {}, 0};
    }
    if (input.size() < kHeaderBytes) {
        return {};
    }

    const auto type = static_cast<FrameType>(
        static_cast<std::uint8_t>(input[kFrameLengthBytes]));
    if (!IsKnownType(type)) {
        return {DecodeStatus::kInvalidType, FrameType::kRequest, {}, 0};
    }
    if (input.size() - kFrameLengthBytes < *body_size) {
        return {};
    }

    return {
        DecodeStatus::kFrameReady,
        type,
        input.substr(kHeaderBytes, *body_size - kTypeBytes),
        kFrameLengthBytes + *body_size,
    };
}

} // namespace bridgerpc::protocol
