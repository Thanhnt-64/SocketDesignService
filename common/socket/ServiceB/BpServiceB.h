// BpServiceB.h
#pragma once
#include "IServiceB.h"
#include "CSocket.h"
#include "Message.h"

class BpServiceB : public IServiceB {
public:
    BpServiceB(std::shared_ptr<CSocket> sock) : socket_(sock) {}
    void callback1() override {
        SocketBuffer buf = serializeEvent(1, "event1");
        socket_->send(buf);
    }
    void callback2() override {
        SocketBuffer buf = serializeEvent(2, "event2");
        socket_->send(buf);
    }
private:
    std::shared_ptr<CSocket> socket_;
    SocketBuffer serializeEvent(int what, const std::string& payload) {
        SocketBuffer buf;
        buf.push_back(static_cast<uint8_t>(what));
        buf.insert(buf.end(), payload.begin(), payload.end());
        return buf;
    }
};
