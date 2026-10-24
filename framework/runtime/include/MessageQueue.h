#pragma once

#include "Message.h"

#include <condition_variable>
#include <mutex>
#include <optional>
#include <queue>

class MessageQueue {
  public:
    void enqueue(Message msg);
    std::optional<Message> next();
    void quit();

  private:
    std::queue<Message> queue_;
    std::mutex mtx_;
    std::condition_variable cv_;
    bool quitting_ = false;
};
