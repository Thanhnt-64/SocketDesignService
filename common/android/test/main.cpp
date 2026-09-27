#include "Handler.h"
#include "Looper.h"

#include <chrono>
#include <iostream>
#include <thread>

namespace {

constexpr int kWhatPing = 1;
constexpr int kWhatQuit = 99;

void log(const char* tag, const Message& msg) {
    std::cout << tag
              << " thread=" << std::this_thread::get_id()
              << " what=" << msg.what
              << " payload=\"" << msg.payload << "\"\n";
}

class ServiceHandler : public Handler {
public:
    using Handler::Handler;

    void handleMessage(const Message& msg) override {
        log("[ServiceHandler]", msg);
        if (msg.what == kWhatQuit) {
            looper().quit();
        }
    }
};

class LogHandler : public Handler {
public:
    using Handler::Handler;

    void handleMessage(const Message& msg) override {
        log("[LogHandler]    ", msg);
    }
};

}  // namespace

int main() {
    std::cout << "[main]           thread=" << std::this_thread::get_id() << "\n";

    Looper looper;
    ServiceHandler service(looper);
    LogHandler logger(looper);

    std::thread looperThread([&looper] {
        std::cout << "[Looper]         thread=" << std::this_thread::get_id()
                  << " loop() start\n";
        looper.loop();
        std::cout << "[Looper]         loop() exit\n";
    });

    logger.sendMessage(kWhatPing, "from logger");
    service.sendMessage(kWhatPing, "first");
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    service.sendMessage(kWhatPing, "second");
    service.sendMessage(kWhatQuit, "bye");

    looperThread.join();
    std::cout << "[main]           done\n";
    return 0;
}
