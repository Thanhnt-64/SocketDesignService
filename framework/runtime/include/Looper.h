#pragma once

#include "MessageQueue.h"

#include <atomic>

class Looper {
  public:
    void loop();
    void quit();
    MessageQueue& getQueue();

  private:
    MessageQueue queue_;
    std::atomic<bool> running_{false};
};
