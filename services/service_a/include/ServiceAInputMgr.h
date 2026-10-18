#pragma once

#include "Handler.h"

#include <iostream>

class ServiceAInputMgr {

    class MyHandler : public Handler {
    public:
        explicit MyHandler(Looper& looper) : Handler(looper) {}
        void handleMessage(const Message& msg) override {
            std::cout << "[ServiceA] handleMessage: what=" << msg.what
                      << " payload=" << msg.payload << "\n";
        }
    };
    
public:
    explicit ServiceAInputMgr(Looper& looper) : mHandler(looper) {}

    void sendMessage(int what, std::string payload) {
        mHandler.sendMessage(what, payload);
    }

    void sendMessage(Message msg) {
        mHandler.sendMessage(msg);
    }
};
