#include "Looper.h"
#include "Handler.h"

void Looper::loop() {
    running_ = true;
    while (running_) {
        std::optional<Message> msg = queue_.next();
        if (!msg) {
            running_ = false;
            break;
        }
        if (msg->target != nullptr) {
            msg->target->handleMessage(*msg);
        }
    }
}

void Looper::quit() {
    queue_.quit();
}

MessageQueue& Looper::getQueue() {
    return queue_;
}
