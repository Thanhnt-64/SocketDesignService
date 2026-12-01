#define IPC_LOG_CLASS "MessageQueue"
#include "MessageQueue.h"
#include "Log.h"

void MessageQueue::enqueue(Message msg) {
    {
        std::lock_guard<std::mutex> lock(mtx_);
        if (quitting_) {
            return;
        }
        queue_.push(std::move(msg));
    }
    cv_.notify_one();
}

std::optional<Message> MessageQueue::next() {
    std::unique_lock<std::mutex> lock(mtx_);
    cv_.wait(lock, [this] { return quitting_ || !queue_.empty(); });
    if (queue_.empty()) {
        return std::nullopt;
    }
    Message msg = std::move(queue_.front());
    queue_.pop();
    return msg;
}

void MessageQueue::quit() {
    IPC_LOG_DEBUG("Queue shutdown");
    {
        std::lock_guard<std::mutex> lock(mtx_);
        quitting_ = true;
    }
    cv_.notify_all();
}
