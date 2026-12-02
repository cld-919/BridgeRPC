#include <iostream>
#include <string>

#include <google/protobuf/descriptor.h>

#include "echo.pb.h"

int main()
{
    using bridgerpc::example::EchoRequest;
    using bridgerpc::example::EchoResponse;
    using bridgerpc::example::EchoService;

    EchoRequest request;
    request.set_payload("hello BridgeRPC");

    std::string request_wire;
    if (!request.SerializeToString(&request_wire)) {
        std::cerr << "Failed to serialize request.\n";
        return 1;
    }

    EchoRequest decoded_request;
    if (!decoded_request.ParseFromString(request_wire)) {
        std::cerr << "Failed to parse request.\n";
        return 1;
    }

    // This is an in-process message example; network dispatch is a later stage.
    EchoResponse response;
    response.set_payload(decoded_request.payload());
    std::string response_wire;
    if (!response.SerializeToString(&response_wire)) {
        std::cerr << "Failed to serialize response.\n";
        return 1;
    }

    EchoResponse decoded_response;
    if (!decoded_response.ParseFromString(response_wire)) {
        std::cerr << "Failed to parse response.\n";
        return 1;
    }

    const auto* service = EchoService::descriptor();
    const auto* method = service->FindMethodByName("Echo");
    if (method == nullptr) {
        std::cerr << "Echo method descriptor is missing.\n";
        return 1;
    }

    std::cout << "Service: " << service->full_name() << '\n'
              << "Method: " << method->name() << '\n'
              << "Request payload: " << decoded_request.payload() << '\n'
              << "Response payload: " << decoded_response.payload() << '\n'
              << "Serialized request bytes: " << request_wire.size() << '\n';
    return 0;
}
