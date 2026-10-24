#pragma once
#include "ProtocolMessage.h"
#include <string>

namespace ipc {
// Driver APIs: Request to destination=0, service=0; Response/Error echoes request.
enum class DriverOperation : OperationId {
    Register = 1,
    Resolve = 2,
    Unregister = 3,
    PeerDisconnected = 4
};
struct Registration {
    ServiceId service;
    std::string name;
};
struct ServiceAddress {
    EndpointId endpoint;
    ServiceId service;
};

// Typed control payloads. Business request/event payloads stay opaque.
// Every decoder requires the exact payload size; invalid input throws invalid_argument.
struct ControlCodec {
    static constexpr std::size_t maxNameBytes = 128;
    static Bytes encodeName(const std::string&);
    static std::string decodeName(const Bytes&);
    static Bytes encodeRegistration(const Registration&);
    static Registration decodeRegistration(const Bytes&);
    static Bytes encodeAddress(const ServiceAddress&);
    static ServiceAddress decodeAddress(const Bytes&);
    static Bytes encodeEndpoint(EndpointId);
    static EndpointId decodeEndpoint(const Bytes&);
    static Bytes encodeServiceId(ServiceId);
    static ServiceId decodeServiceId(const Bytes&);
};
} // namespace ipc
