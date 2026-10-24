#include "ControlCodec.h"
#include <stdexcept>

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
void validateName(const std::string& name) {
    if (name.empty() || name.size() > ControlCodec::maxNameBytes)
        throw std::invalid_argument("invalid service name length");
    for (unsigned char c : name)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '-' || c == '.' || c == '/'))
            throw std::invalid_argument("invalid service name character");
}
} // namespace
Bytes ControlCodec::encodeName(const std::string& name) {
    validateName(name);
    Bytes bytes;
    put(bytes, name.size(), 2);
    bytes.insert(bytes.end(), name.begin(), name.end());
    return bytes;
}
std::string ControlCodec::decodeName(const Bytes& bytes) {
    if (bytes.size() < 2 || bytes.size() > maxNameBytes + 2 || get(bytes, 0, 2) != bytes.size() - 2)
        throw std::invalid_argument("invalid name payload length");
    std::string name(bytes.begin() + 2, bytes.end());
    validateName(name);
    return name;
}
Bytes ControlCodec::encodeRegistration(const Registration& registration) {
    auto bytes = encodeServiceId(registration.service);
    auto name = encodeName(registration.name);
    bytes.insert(bytes.end(), name.begin(), name.end());
    return bytes;
}
Registration ControlCodec::decodeRegistration(const Bytes& bytes) {
    if (bytes.size() < 6 || bytes.size() > 6 + maxNameBytes)
        throw std::invalid_argument("invalid registration length");
    return {decodeServiceId(Bytes(bytes.begin(), bytes.begin() + 4)),
            decodeName(Bytes(bytes.begin() + 4, bytes.end()))};
}
Bytes ControlCodec::encodeAddress(const ServiceAddress& address) {
    if (!address.endpoint || !address.service)
        throw std::invalid_argument("reserved service address");
    Bytes bytes;
    put(bytes, address.endpoint, 8);
    put(bytes, address.service, 4);
    return bytes;
}
ServiceAddress ControlCodec::decodeAddress(const Bytes& bytes) {
    if (bytes.size() != 12)
        throw std::invalid_argument("invalid address length");
    ServiceAddress address{get(bytes, 0, 8), static_cast<ServiceId>(get(bytes, 8, 4))};
    if (!address.endpoint || !address.service)
        throw std::invalid_argument("reserved service address");
    return address;
}
Bytes ControlCodec::encodeEndpoint(EndpointId endpoint) {
    if (!endpoint)
        throw std::invalid_argument("reserved endpoint");
    Bytes bytes;
    put(bytes, endpoint, 8);
    return bytes;
}
EndpointId ControlCodec::decodeEndpoint(const Bytes& bytes) {
    if (bytes.size() != 8)
        throw std::invalid_argument("invalid endpoint length");
    auto id = get(bytes, 0, 8);
    if (!id)
        throw std::invalid_argument("reserved endpoint");
    return id;
}
Bytes ControlCodec::encodeServiceId(ServiceId service) {
    if (!service)
        throw std::invalid_argument("service zero is reserved for Driver");
    Bytes bytes;
    put(bytes, service, 4);
    return bytes;
}
ServiceId ControlCodec::decodeServiceId(const Bytes& bytes) {
    if (bytes.size() != 4)
        throw std::invalid_argument("invalid service ID length");
    auto service = static_cast<ServiceId>(get(bytes, 0, 4));
    if (!service)
        throw std::invalid_argument("service zero is reserved for Driver");
    return service;
}
} // namespace ipc
