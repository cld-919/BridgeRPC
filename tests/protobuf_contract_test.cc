#include <iostream>
#include <string>

#include <google/protobuf/descriptor.h>

#include "echo.pb.h"

namespace {

using bridgerpc::example::EchoRequest;
using bridgerpc::example::EchoResponse;
using bridgerpc::example::EchoService;

int failures = 0;
int checks = 0;

// Keep checks active in Release builds as well as Debug builds.
bool Expect(bool condition, const char* description)
{
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << description << '\n';
    }
    return condition;
}

void CheckRequestWireContract()
{
    const std::string payload("A\0B", 3);
    // Field 1, length-delimited, length 3, followed by the binary payload.
    const std::string fixture("\x0a\x03" "A\0B", 5);

    EchoRequest request;
    request.set_payload(payload);
    std::string wire;
    Expect(request.SerializeToString(&wire), "request serialization succeeds");
    Expect(wire == fixture, "request preserves field number 1 and bytes encoding");

    EchoRequest decoded;
    if (Expect(decoded.ParseFromString(fixture), "request fixture parses")) {
        Expect(decoded.payload() == payload, "request preserves embedded NUL");
    }
}

void CheckResponseWireContract()
{
    const std::string payload("R\0S", 3);
    const std::string fixture("\x0a\x03" "R\0S", 5);

    EchoResponse response;
    response.set_payload(payload);
    std::string wire;
    Expect(response.SerializeToString(&wire), "response serialization succeeds");
    Expect(wire == fixture, "response preserves field number 1 and bytes encoding");

    EchoResponse decoded;
    if (Expect(decoded.ParseFromString(fixture), "response fixture parses")) {
        Expect(decoded.payload() == payload, "response preserves embedded NUL");
    }
}

void CheckEmptyPayload()
{
    EchoRequest request;
    EchoResponse response;
    Expect(request.ParseFromString(std::string()), "empty request is valid");
    Expect(response.ParseFromString(std::string()), "empty response is valid");
    Expect(request.payload().empty(), "empty request payload remains empty");
    Expect(response.payload().empty(), "empty response payload remains empty");
}

void CheckMalformedPayload()
{
    // The payload declares length 3, but only 2 payload bytes follow.
    const std::string truncated("\x0a\x03" "AB", 4);
    const std::string unfinished_length("\x0a\x80", 2);
    EchoRequest request;
    EchoResponse response;
    Expect(!request.ParseFromString(truncated), "truncated request is rejected");
    Expect(!response.ParseFromString(truncated), "truncated response is rejected");
    Expect(!request.ParseFromString(unfinished_length),
           "unfinished length varint is rejected");
}

void CheckUnknownFieldCompatibility()
{
    std::string fixture("\x0a\x02" "ok", 4);
    // Unknown field 99, wire type varint, value 1.
    fixture.append("\x98\x06\x01", 3);

    EchoRequest request;
    EchoResponse response;
    if (Expect(request.ParseFromString(fixture), "request accepts unknown field")) {
        Expect(request.payload() == "ok", "request keeps known payload");
    }
    if (Expect(response.ParseFromString(fixture), "response accepts unknown field")) {
        Expect(response.payload() == "ok", "response keeps known payload");
    }
}

void CheckServiceContract()
{
    const auto* service = EchoService::descriptor();
    if (!Expect(service != nullptr, "generic service descriptor is generated")) {
        return;
    }
    Expect(service->full_name() == "bridgerpc.example.EchoService",
           "service full name is stable");
    Expect(service->method_count() == 1, "service exports one method");

    const auto* method = service->FindMethodByName("Echo");
    if (!Expect(method != nullptr, "Echo method is generated")) {
        return;
    }
    Expect(method->input_type() == EchoRequest::descriptor(),
           "Echo input type matches request schema");
    Expect(method->output_type() == EchoResponse::descriptor(),
           "Echo output type matches response schema");
}

} // namespace

int main()
{
    CheckRequestWireContract();
    CheckResponseWireContract();
    CheckEmptyPayload();
    CheckMalformedPayload();
    CheckUnknownFieldCompatibility();
    CheckServiceContract();

    if (failures != 0) {
        std::cerr << failures << " of " << checks << " checks failed.\n";
        return 1;
    }
    std::cout << "All " << checks << " Protobuf contract checks passed.\n";
    return 0;
}
