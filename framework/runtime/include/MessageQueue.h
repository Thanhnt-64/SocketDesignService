#pragma once
#include "Message.h"
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <optional>

class MessageQueue {
  public:
    void enqueue(Message msg);
    bool enqueueDelayed(Message msg, std::chrono::milliseconds delay);
    void remove(Handler* target, int what);
    std::optional<Message> next();
    void quit();

  private:
    using Clock = std::chrono::steady_clock;
    // A multimap preserves insertion order for equal deadlines.
    std::multimap<Clock::time_point, Message> queue_;
    std::mutex mtx_;
    std::condition_variable cv_;
    bool quitting_ = false;
};
