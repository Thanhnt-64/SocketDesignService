#pragma once

#include <string>

class Handler;

struct Message {
    int what = 0;
    std::string payload;
    Handler* target = nullptr;

    Message() = default;
    Message(int what, std::string payload, Handler* target = nullptr)
        : what(what), payload(std::move(payload)), target(target) {
    }
};
