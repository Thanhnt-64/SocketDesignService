#define IPC_LOG_CLASS "ValueHandler"
#include "ValueHandler.h"
#include "Log.h"
#include <chrono>
#include <stdexcept>

namespace demo::a {
void ValueHandler::post(std::int32_t value) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (pending_.size() >= 64)
        throw std::runtime_error("Handler queue overflow");
    pending_.push_back(value);
    sendMessage(1);
}

void ValueHandler::handleMessage(const Message&) {
    std::lock_guard<std::mutex> lock(mutex_);
    last_ = pending_.front();
    pending_.pop_front();
    IPC_LOG_INFO("Handled value=" << *last_);
    ready_.notify_all();
}

bool ValueHandler::waitFor(std::int32_t value) {
    std::unique_lock<std::mutex> lock(mutex_);
    return ready_.wait_for(lock, std::chrono::seconds(4), [&] { return last_ == value; });
}
} // namespace demo::a
