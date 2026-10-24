#include "Handler.h"
#include "Looper.h"

#include <cassert>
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

int main() {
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
