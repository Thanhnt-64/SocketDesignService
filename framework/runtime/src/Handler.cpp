#define IPC_LOG_CLASS "Handler"
#include "Handler.h"
#include "Log.h"

Handler::Handler(Looper& looper) : looper_(looper) {
}

void Handler::sendMessage(int what, std::string payload) {
    sendMessage(Message{what, std::move(payload), this});
}

void Handler::sendMessage(Message msg) {
    IPC_LOG_TRACE("Enqueue what=" << msg.what << " bytes=" << msg.payload.size());
    if (msg.target == nullptr) {
        msg.target = this;
    }
    looper_.getQueue().enqueue(std::move(msg));
}

bool Handler::sendMessageDelayed(int what, std::chrono::milliseconds delay, std::string payload) {
    return looper_.getQueue().enqueueDelayed(Message{what, std::move(payload), this}, delay);
}

void Handler::removeMessages(int what) {
    looper_.getQueue().remove(this, what);
}
