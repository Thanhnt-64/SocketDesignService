#include "MessageProtocol.h"
#include "MessageLog.h"

namespace ipc {
namespace {
void put(Bytes& bytes, std::uint64_t value, unsigned width) {
    for (unsigned n = width; n > 0; --n)
        bytes.push_back(static_cast<std::uint8_t>(value >> ((n - 1) * 8)));
}
std::uint64_t get(const Bytes& bytes, std::size_t offset, unsigned width) {
    std::uint64_t value = 0;
    for (unsigned n = 0; n < width; ++n)
        value = (value << 8) | bytes[offset + n];
    return value;
}
void validate(const ProtocolMessage& message) {
    switch (message.type) {
    case MessageType::Request:
    case MessageType::Response:
    case MessageType::Error:
        if (!message.request)
            throw std::invalid_argument("correlated message needs request ID");
        break;
    case MessageType::Event:
        if (message.request)
            throw std::invalid_argument("event request ID must be zero");
        break;
    default:
        throw std::invalid_argument("unknown message type");
    }
    switch (message.status) {
    case Status::Ok:
    case Status::NotFound:
    case Status::AlreadyExists:
    case Status::InvalidRequest:
    case Status::Unavailable:
    case Status::InternalError:
    case Status::PermissionDenied:
        break;
    default:
        throw std::invalid_argument("unknown status");
    }
    if (message.type == MessageType::Error && message.status == Status::Ok)
        throw std::invalid_argument("Error message needs a non-OK status");
    if (message.type != MessageType::Error && message.status != Status::Ok)
        throw std::invalid_argument("only Error messages carry non-OK status");
}
} // namespace

Bytes MessageProtocol::encode(const ProtocolMessage& message) {
    IPC_LOG_DEBUG_CTX("protocol",
                      "MessageProtocol",
                      logTrace(message),
                      "Encode type=" << static_cast<int>(message.type)
                                     << " payload_bytes=" << message.payload.size());
    validate(message);
    if (message.payload.size() > FrameCodec::maxWireSize - FrameCodec::headerSize)
        throw std::invalid_argument("payload exceeds protocol limit");
    Bytes bytes;
    bytes.reserve(FrameCodec::headerSize + message.payload.size());
    bytes.insert(bytes.end(),
                 {0xff, 0xfe, FrameCodec::version, static_cast<std::uint8_t>(message.type)});
    put(bytes, message.payload.size(), 4);
    put(bytes, message.source, 8);
    put(bytes, message.destination, 8);
    put(bytes, message.service, 4);
    put(bytes, message.operation, 4);
    put(bytes, message.request, 8);
    put(bytes, static_cast<std::uint32_t>(message.status), 4);
    bytes.insert(bytes.end(), message.payload.begin(), message.payload.end());
    return bytes;
}

ProtocolMessage MessageProtocol::decode(const Bytes& bytes) {
    if (FrameCodec::frameSize(bytes) != bytes.size()) {
        IPC_LOG_WARN("protocol", "MessageProtocol", "Frame length mismatch bytes=" << bytes.size());
        throw std::invalid_argument("frame length mismatch");
    }
    ProtocolMessage message;
    message.type = static_cast<MessageType>(bytes[3]);
    message.source = get(bytes, 8, 8);
    message.destination = get(bytes, 16, 8);
    message.service = static_cast<ServiceId>(get(bytes, 24, 4));
    message.operation = static_cast<OperationId>(get(bytes, 28, 4));
    message.request = get(bytes, 32, 8);
    message.status = static_cast<Status>(get(bytes, 40, 4));
    validate(message);
    IPC_LOG_DEBUG_CTX("protocol",
                      "MessageProtocol",
                      logTrace(message),
                      "Decode type=" << static_cast<int>(message.type)
                                     << " bytes=" << bytes.size());
    message.payload.assign(bytes.begin() + FrameCodec::headerSize, bytes.end());
    return message;
}
} // namespace ipc
