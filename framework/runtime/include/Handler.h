#pragma once

#include "Looper.h"
#include "Message.h"

#include <string>

class Handler {
  public:
    explicit Handler(Looper& looper);
    virtual ~Handler() = default;

    Handler(const Handler&) = delete;
    Handler& operator=(const Handler&) = delete;

    void sendMessage(int what, std::string payload = {});
    void sendMessage(Message msg);
    bool sendMessageDelayed(int what, std::chrono::milliseconds delay, std::string payload = {});
    void removeMessages(int what);

    virtual void handleMessage(const Message& msg) = 0;

  protected:
    Looper& looper() {
        return looper_;
    }

  private:
    Looper& looper_;
};
