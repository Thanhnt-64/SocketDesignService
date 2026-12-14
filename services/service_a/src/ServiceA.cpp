#define IPC_LOG_SERVICE "service_a"
#define IPC_LOG_CLASS "Observer"
#include "ServiceBApi.h"
#include "ServiceA.h"
#include "Log.h"
#include "Handler.h"
#include <condition_variable>
#include <deque>
#include <iostream>

namespace {
void require(bool value, const char* text) {
    if (!value)
        throw std::runtime_error(text);
}
class Observer final : public Handler {
  public:
    using Handler::Handler;
    void receive(demo::b::Event event) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!active_)
            return;
        if (!token_) {
            if (early_.size() >= 64)
                throw std::runtime_error("early event overflow");
            early_.push_back(event);
        } else if (event.subscription == token_)
            enqueue(event);
    }
    void activate(std::uint64_t token) {
        IPC_LOG_INFO("Activate token=" << token);
        std::lock_guard<std::mutex> lock(mutex_);
        token_ = token;
        for (auto event : early_)
            if (event.subscription == token_)
                enqueue(event);
        early_.clear();
    }
    void deactivate() {
        std::lock_guard<std::mutex> lock(mutex_);
        active_ = false;
        early_.clear();
    }
    bool wait(std::int32_t value) {
        std::unique_lock<std::mutex> lock(mutex_);
        return cv_.wait_for(lock, std::chrono::seconds(4), [&] {
            return !values_.empty() && values_.back() == value;
        });
    }

  private:
    void enqueue(demo::b::Event event) {
        // The Handler message wakes the looper. Keep typed values locally.
        if (queued_.size() >= 64)
            throw std::runtime_error("Handler queue overflow");
        queued_.push_back(event);
        sendMessage(1);
    }
    void handleMessage(const Message&) override {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto event = queued_.front();
        queued_.pop_front();
        IPC_LOG_INFO("Handle event token=" << event.subscription << " value=" << event.value);
        if (active_ && event.subscription == token_) {
            if (values_.size() >= 64)
                values_.pop_front();
            values_.push_back(event.value);
            cv_.notify_all();
        }
    }
    std::mutex mutex_;
    std::condition_variable cv_;
    bool active_ = true;
    std::uint64_t token_ = 0;
    std::deque<demo::b::Event> early_;
    std::deque<std::int32_t> values_;
    std::deque<demo::b::Event> queued_;
};
} // namespace

namespace demo::a {
std::int32_t ServiceA::ping(std::int32_t value) {
    return value;
}

void ServiceA::run(ipc::rpc::Binder binder, const std::string& mode) {
    auto service = binder.getService<demo::b::Api>();
    if (mode == "--count") {
        std::cout << "COUNT " << service.subscriberCount() << std::endl;
        return;
    }
    require(service.add(20, 22) == 42, "add failed");
    require(service.callPeer(99) == 99, "reverse API through Driver failed");
    auto observer = binder.makeHandler<Observer>();
    service.onChanged([observer](demo::b::Event event) { observer->receive(event); });
    const auto token = service.subscribe();
    observer->activate(token);
    require(service.set(42) == 42 && observer->wait(42), "event did not reach Handler/Looper");
    if (mode == "--linger") {
        std::cout << "SUBSCRIBED " << token << std::endl;
        binder.waitForSignal();
    }
    observer->deactivate();
    service.onChanged({});
    require(service.unsubscribe(token), "unsubscribe failed");
    if (mode == "--test")
        require(service.subscriberCount() == 0, "subscription leaked after unsubscribe");
    require(service.set(43) == 43, "set after unsubscribe failed");
    std::cout << "PASS service_a API/reverse-API/event/Handler/unsubscribe" << std::endl;
}
} // namespace demo::a
