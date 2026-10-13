#pragma once

#include <cstdint>

class MessageProtocol {
public:
    MessageProtocol();
    ~MessageProtocol();

    void setDestination(const std::string& destination);
    void setSource(const std::string& source);
    void setLength(uint16_t length);
    void setServiceID(uint32_t serviceID);
    void setType(uint8_t type);
    void setMethodID(uint8_t methodID);
    void setPayload(const SocketBuffer& payload);

    std::string getDestination() const;
    std::string getSource() const;
    uint16_t getLength() const;
    uint32_t getServiceID() const;
    uint8_t getType() const;
    uint8_t getMethodID() const;
    SocketBuffer getPayload() const;

    void stringToBytes(const std::string& str, uint8_t* bytes);
    void bytesToString(const uint8_t* bytes, std::string& str);

    std::vector<uint8_t> toBytes() const;
    MessageProtocol fromBytes(const uint8_t* data, size_t size);
    uint8_t getFirstByte() const;
    uint8_t getSecondByte() const;

private:
    uint8_t firstByte_;     // 0xFF
    uint8_t secondeByte_;   // 0xFE
    std::string destination_; // destination of the message-> 16 bytes
    std::string source_; // source of the message-> 16 bytes
    uint16_t length_;       // total length of the message
    uint32_t serviceID_;    // where is source -> mapping (polymorphism)
    uint8_t type_;          // type of the message -> 1: Transact, 2: onTransact
    uint8_t methodID_;      // method ID  -> define by each service
    SocketBuffer payload_;  // payload of the message
};


