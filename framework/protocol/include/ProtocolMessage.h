#pragma once
#include "Bytes.h"

namespace ipc {
using EndpointId = std::uint64_t;
using ServiceId = std::uint32_t;
using OperationId = std::uint32_t;
using RequestId = std::uint64_t;
inline constexpr EndpointId driverEndpoint = 0;
inline constexpr ServiceId driverService = 0;

enum class MessageType : std::uint8_t { Request = 1, Response = 2, Event = 3, Error = 4 };
enum class Status : std::uint32_t {
    Ok = 0,
    NotFound = 1,
    AlreadyExists = 2,
    InvalidRequest = 3,
    Unavailable = 4,
    InternalError = 5,
    PermissionDenied = 6
};

// Routing identities are assigned/verified by Driver, not trusted from the wire.
struct ProtocolMessage {
    MessageType type = MessageType::Request;
    EndpointId source = driverEndpoint;
    EndpointId destination = driverEndpoint;
    ServiceId service = driverService;
    OperationId operation = 0;
    RequestId request = 0;
    Status status = Status::Ok;
    Bytes payload;
};
} // namespace ipc
