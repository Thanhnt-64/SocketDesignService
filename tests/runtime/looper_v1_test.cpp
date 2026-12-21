#include "Handler.h"
#include "Looper.h"

#include <cassert>
#include <chrono>
#include <stdexcept>
#include <string>
#include <thread>

class TestHandler : public Handler {
  public:
    using Handler::Handler;

    int lastWhat = -1;
    std::string lastPayload;
    int count = 0;

    void handleMessage(const Message& msg) override {
        lastWhat = msg.what;
        lastPayload = msg.payload;
        ++count;
        if (msg.what == 99) {
            looper().quit();
        }
    }
};

void delayedMessages() {
    using namespace std::chrono_literals;
    Looper loop;
    TestHandler first(loop), second(loop);
    auto& queue = loop.getQueue();
    auto check = [](bool condition) {
        if (!condition)
            throw std::runtime_error("delayed message ordering or cancellation failed");
    };

    // A new earlier deadline must wake a consumer waiting for the long timer.
    check(first.sendMessageDelayed(7, 0ms));
    check(second.sendMessageDelayed(7, 0ms, "other handler"));
    first.removeMessages(7);
    check(first.sendMessageDelayed(2, 1h));
    std::thread worker([&] { loop.loop(); });
    auto start = std::chrono::steady_clock::now();
    first.sendMessage(1, "immediate");
    check(first.sendMessageDelayed(99, 80ms, "quit"));
    worker.join();
    check(std::chrono::steady_clock::now() - start >= 80ms);
    check(first.count == 2 && first.lastWhat == 99);
    check(second.count == 1 && second.lastPayload == "other handler");
    check(!first.sendMessageDelayed(3, 1ms));
    check(!queue.next());

    Looper drain;
    TestHandler target(drain);
    check(!target.sendMessageDelayed(0, -1ms));
    check(!target.sendMessageDelayed(0, std::chrono::milliseconds::max()));
    target.sendMessage(3);
    target.sendMessage(4);
    check(target.sendMessageDelayed(5, 1h));
    drain.quit();
    drain.loop();
    check(target.count == 2 && target.lastWhat == 4);
}

int main() {
    delayedMessages();
    Looper looper;
    TestHandler handler(looper);

    std::thread worker([&looper] { looper.loop(); });

    handler.sendMessage(1, "hello");
    handler.sendMessage(99, "quit");

    worker.join();

    assert(handler.count == 2);
    assert(handler.lastWhat == 99);
    assert(handler.lastPayload == "quit");
    return 0;
}
