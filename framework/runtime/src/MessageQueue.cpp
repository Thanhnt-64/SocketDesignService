#include "MessageQueue.h"

void MessageQueue::enqueue(Message msg) {
    enqueueDelayed(std::move(msg), std::chrono::milliseconds::zero());
}

bool MessageQueue::enqueueDelayed(Message msg, std::chrono::milliseconds delay) {
    std::lock_guard<std::mutex> lock(mtx_);
    const auto now = Clock::now();
    if (quitting_ || delay.count() < 0 ||
        delay > std::chrono::duration_cast<std::chrono::milliseconds>(Clock::time_point::max() - now))
        return false;
    auto it = queue_.emplace(now + delay, std::move(msg));
    if (it == queue_.begin())
        cv_.notify_one();
    return true;
}

void MessageQueue::remove(Handler* target, int what) {
    std::lock_guard<std::mutex> lock(mtx_);
    for (auto it = queue_.begin(); it != queue_.end();) {
        if (it->second.target == target && it->second.what == what)
            it = queue_.erase(it);
        else
            ++it;
    }
    cv_.notify_one();
}

std::optional<Message> MessageQueue::next() {
    std::unique_lock<std::mutex> lock(mtx_);
    for (;;) {
        if (queue_.empty()) {
            if (quitting_)
                return std::nullopt;
            cv_.wait(lock);
            continue;
        }
        const auto deadline = queue_.begin()->first;
        if (deadline > Clock::now()) {
            cv_.wait_until(lock, deadline);
            continue;
        }
        auto node = queue_.extract(queue_.begin());
        return std::move(node.mapped());
    }
}

void MessageQueue::quit() {
    std::lock_guard<std::mutex> lock(mtx_);
    quitting_ = true;
    // Drain ready work, never keep the owner alive for a future retry.
    queue_.erase(queue_.upper_bound(Clock::now()), queue_.end());
    cv_.notify_all();
}
