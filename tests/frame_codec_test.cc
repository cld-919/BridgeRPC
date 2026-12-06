#include <iostream>
#include <string>
#include <string_view>

#include "bridgerpc/protocol/frame_codec.h"

namespace {

using bridgerpc::protocol::DecodeFrame;
using bridgerpc::protocol::DecodeStatus;
using bridgerpc::protocol::EncodeFrame;
using bridgerpc::protocol::FrameType;
using bridgerpc::protocol::kMaxFramePayloadBytes;

constexpr std::string_view kBinaryPayload{"A\0B", 3};
constexpr std::string_view kRequestWire{"\x00\x00\x00\x04\x01" "A\0B", 8};
constexpr std::string_view kEmptyResponseWire{"\x00\x00\x00\x01\x02", 5};

int failures = 0;

bool Expect(bool condition, const char* description)
{
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << description << '\n';
    }
    return condition;
}

void CheckWireLayout()
{
    const auto request = EncodeFrame(FrameType::kRequest, kBinaryPayload);
    Expect(request && *request == kRequestWire, "request wire format matches fixture");

    const auto response = EncodeFrame(FrameType::kResponse, {});
    Expect(response && *response == kEmptyResponseWire, "empty response matches fixture");

    constexpr std::string_view error_payload{"\x08\x03", 2};
    constexpr std::string_view error_fixture{"\x00\x00\x00\x03\x03\x08\x03", 7};
    const auto error = EncodeFrame(FrameType::kError, error_payload);
    Expect(error && *error == error_fixture, "error frame matches its separate wire type");
    const auto decoded_error = DecodeFrame(error_fixture);
    Expect(decoded_error.status == DecodeStatus::kFrameReady &&
               decoded_error.type == FrameType::kError && decoded_error.payload == error_payload,
           "error frame decodes as an error without changing successful responses");

    const auto decoded = DecodeFrame(kRequestWire);
    Expect(decoded.status == DecodeStatus::kFrameReady && decoded.type == FrameType::kRequest,
           "request type survives decoding");
    Expect(decoded.payload == kBinaryPayload && decoded.bytes_consumed == kRequestWire.size(),
           "request keeps its embedded NUL and reports the full frame length");
}

void CheckPartialFrame()
{
    for (std::size_t size = 0; size < kRequestWire.size(); ++size) {
        const auto result = DecodeFrame(kRequestWire.substr(0, size));
        Expect(result.status == DecodeStatus::kNeedMoreData && result.bytes_consumed == 0,
               "every incomplete prefix and payload remains unconsumed");
    }
}

void CheckMultipleFrames()
{
    std::string wire(kRequestWire);
    wire.append(kEmptyResponseWire);
    wire.append(kRequestWire.substr(0, 3));

    std::string_view unread(wire);
    const auto first = DecodeFrame(unread);
    if (!Expect(first.status == DecodeStatus::kFrameReady &&
                first.bytes_consumed == kRequestWire.size() && first.payload == kBinaryPayload,
                "first frame ends before the next frame")) {
        return;
    }
    unread.remove_prefix(first.bytes_consumed);

    const auto second = DecodeFrame(unread);
    if (!Expect(second.status == DecodeStatus::kFrameReady && second.type == FrameType::kResponse &&
                second.bytes_consumed == kEmptyResponseWire.size() && second.payload.empty(),
                "second frame is an empty response")) {
        return;
    }
    unread.remove_prefix(second.bytes_consumed);

    const auto remainder = DecodeFrame(unread);
    Expect(remainder.status == DecodeStatus::kNeedMoreData && remainder.bytes_consumed == 0,
           "the next partial prefix remains available for another read");
}

void CheckLimitsAndInvalidInput()
{
    std::string payload(kMaxFramePayloadBytes, 'x');
    const auto frame = EncodeFrame(FrameType::kResponse, payload);
    if (Expect(frame.has_value(), "payload exactly at the limit encodes")) {
        const auto decoded = DecodeFrame(*frame);
        Expect(decoded.status == DecodeStatus::kFrameReady && decoded.payload == payload,
               "maximum payload is decoded intact");
    }

    payload.push_back('x');
    Expect(!EncodeFrame(FrameType::kResponse, payload), "oversized payload is refused at encoding");
    Expect(!EncodeFrame(static_cast<FrameType>(4), {}), "unrecognized type is refused at encoding");

    const auto oversized = DecodeFrame(std::string_view{"\x00\x10\x00\x02", 4});
    Expect(oversized.status == DecodeStatus::kInvalidLength && oversized.bytes_consumed == 0,
           "oversized length is refused without waiting for the body");
    const auto zero = DecodeFrame(std::string_view{"\x00\x00\x00\x00", 4});
    Expect(zero.status == DecodeStatus::kInvalidLength && zero.bytes_consumed == 0,
           "a frame must include a type byte");
    const auto invalid_type = DecodeFrame(std::string_view{"\x00\x00\x00\x01\x04", 5});
    Expect(invalid_type.status == DecodeStatus::kInvalidType && invalid_type.bytes_consumed == 0,
           "unknown type is refused without consuming input");
}

} // namespace

int main()
{
    CheckWireLayout();
    CheckPartialFrame();
    CheckMultipleFrames();
    CheckLimitsAndInvalidInput();

    if (failures != 0) {
        return 1;
    }
    std::cout << "Frame wire format, partial reads, consecutive frames and size limits passed.\n";
}
