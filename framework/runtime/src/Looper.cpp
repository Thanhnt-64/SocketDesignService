#define IPC_LOG_CLASS "Looper"
#include "Looper.h"
#include "Log.h"
#include "Handler.h"

void Looper::loop() {
    IPC_LOG_INFO("Loop started");
    running_ = true;
    while (running_) {
        std::optional<Message> msg = queue_.next();
        if (!msg) {
            running_ = false;
            break;
        }
        if (msg->target != nullptr) {
            IPC_LOG_TRACE("Dispatch what=" << msg->what);
            msg->target->handleMessage(*msg);
        }
    }
}

void Looper::quit() {
    IPC_LOG_INFO("Quit requested");
    queue_.quit();
}

MessageQueue& Looper::getQueue() {
    return queue_;
}
