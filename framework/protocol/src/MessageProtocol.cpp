#include "MessageProtocol.h"

MessageProtocol::MessageProtocol()
    : firstByte_(0xFF), secondeByte_(0xFE), length_(0), serviceID_(0), type_(0), methodID_(0) {}

MessageProtocol::~MessageProtocol() {}

void MessageProtocol::setDestination(const std::string& destination) {
    destination_ = destination;
}

void MessageProtocol::setSource(const std::string& source) {
    source_ = source;
}

void MessageProtocol::setLength(uint16_t length) {
    length_ = length;
}

void MessageProtocol::setServiceID(uint32_t serviceID) {
    serviceID_ = serviceID;
}

void MessageProtocol::setType(uint8_t type) {
    type_ = type;
}

void MessageProtocol::setMethodID(uint8_t methodID) {
    methodID_ = methodID;
}

void MessageProtocol::setPayload(const SocketBuffer& payload) {
    payload_ = payload;
}

std::string MessageProtocol::getDestination() const {
    return destination_;
}

std::string MessageProtocol::getSource() const {
    return source_;
}

uint16_t MessageProtocol::getLength() const {
    return length_;
}

uint32_t MessageProtocol::getServiceID() const {
    return serviceID_;
}

uint8_t MessageProtocol::getType() const {
    return type_;
}

uint8_t MessageProtocol::getMethodID() const {
    return methodID_;
}

SocketBuffer MessageProtocol::getPayload() const {
    return payload_;
}

uint8_t MessageProtocol::getFirstByte() const {
    return firstByte_;
}

uint8_t MessageProtocol::getSecondByte() const{
    return secondeByte_;
}

void MessageProtocol::stringToBytes(const std::string& str, uint8_t* bytes) {
    memcpy(bytes, str.c_str(), str.size() + 1); // copy cả '\0'
}

void MessageProtocol::bytesToString(const uint8_t* bytes, std::string& str) {
    str = std::string(reinterpret_cast<const char*>(bytes));
}

std::vector<uint8_t> MessageProtocol::toBytes() const {
    std::vector<uint8_t> buf;

    // Magic bytes
    buf.push_back(firstByte_);
    buf.push_back(secondeByte_);

    // Destination (16 bytes, pad hoặc truncate)
    std::string dest = destination_;
    dest.resize(16, '\0');
    buf.insert(buf.end(), dest.begin(), dest.end());

    // Source (16 bytes)
    std::string src = source_;
    src.resize(16, '\0');
    buf.insert(buf.end(), src.begin(), src.end());

    // Length (2 bytes, network order)
    uint16_t len = htons(length_);
    buf.insert(buf.end(), reinterpret_cast<uint8_t*>(&len), reinterpret_cast<uint8_t*>(&len) + sizeof(len));

    // ServiceID (4 bytes)
    uint32_t sid = htonl(serviceID_);
    buf.insert(buf.end(), reinterpret_cast<uint8_t*>(&sid), reinterpret_cast<uint8_t*>(&sid) + sizeof(sid));

    // Type (1 byte)
    buf.push_back(type_);

    // MethodID (1 byte)
    buf.push_back(methodID_);

    // Payload (raw bytes)
    buf.insert(buf.end(), payload_.begin(), payload_.end());

    return buf;
}


MessageProtocol MessageProtocol::fromBytes(const uint8_t* data, size_t size) {
    MessageProtocol msg;
    size_t offset = 0;

    msg.firstByte_ = data[offset++];
    msg.secondeByte_ = data[offset++];

    msg.destination_ = std::string(reinterpret_cast<const char*>(data + offset), 16);
    offset += 16;

    msg.source_ = std::string(reinterpret_cast<const char*>(data + offset), 16);
    offset += 16;

    uint16_t len;
    memcpy(&len, data + offset, sizeof(len));
    msg.length_ = ntohs(len);
    offset += sizeof(len);

    uint32_t sid;
    memcpy(&sid, data + offset, sizeof(sid));
    msg.serviceID_ = ntohl(sid);
    offset += sizeof(sid);

    msg.type_ = data[offset++];
    msg.methodID_ = data[offset++];

    msg.payload_.assign(data + offset, data + size);

    return msg;
}
