#pragma once

#include "Handler.h"

#include <iostream>

class ServiceAInputMgr : public Handler {
public:
    explicit ServiceAInputMgr(Looper& looper) : Handler(looper) {}

    void handleMessage(const Message& msg) override {
        std::cout << "[ServiceA] handleMessage: what=" << msg.what
                  << " payload=" << msg.payload << "\n";
    }
};
