#include "Handler.h"

Handler::Handler(Looper& looper) : looper_(looper) {
}

void Handler::sendMessage(int what, std::string payload) {
    sendMessage(Message{what, std::move(payload), this});
}

void Handler::sendMessage(Message msg) {
    if (msg.target == nullptr) {
        msg.target = this;
    }
    looper_.getQueue().enqueue(std::move(msg));
}
