#include "Service.h"
#include "Log.h"
#include "Process.h"
#include "Handler.h"
#include <condition_variable>
#include <csignal>
#include <deque>
#include <iostream>

namespace {
void require(bool value, const char* text) {
    if (!value)
        throw std::runtime_error(text);
}
class Service final : public ipc::rpc::IService {
    ipc::rpc::Reply
    invoke(ipc::OperationId method, const ipc::Bytes& payload, const ipc::rpc::Context&) override {
        if (method != static_cast<ipc::OperationId>(demo::Operation::Ping))
            return {ipc::Status::NotFound, {}};
        return {ipc::Status::Ok, demo::Codec::integer(demo::Codec::integer(payload))};
    }
};
struct Loop {
    Looper looper;
    std::thread thread{[this] { looper.loop(); }};
    bool stopped = false;
    void stop() {
        if (!stopped) {
            stopped = true;
            looper.quit();
            thread.join();
        }
    }
    ~Loop() {
        stop();
    }
};
class Observer final : public Handler {
  public:
    Observer(Looper& looper, ipc::EndpointId provider) : Handler(looper), provider_(provider) {
    }
    void receive(const ipc::ProtocolMessage& message) {
        if (message.source != provider_ || message.service != demo::serviceB ||
            message.operation != demo::changed)
            return;
        IPC_LOG_DEBUG("subscription",
                      "Observer",
                      "Receive provider=" << message.source << " bytes=" << message.payload.size());
        auto event = demo::Codec::event(message.payload);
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
        IPC_LOG_INFO("subscription", "Observer", "Activate token=" << token);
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
    void enqueue(demo::Event event) {
        if (queued_.fetch_add(1) >= 64) {
            queued_.fetch_sub(1);
            throw std::runtime_error("Handler queue overflow");
        }
        auto bytes = demo::Codec::event(event);
        sendMessage(1, std::string(bytes.begin(), bytes.end()));
    }
    void handleMessage(const Message& message) override {
        auto event = demo::Codec::event(ipc::Bytes(message.payload.begin(), message.payload.end()));
        IPC_LOG_INFO("service",
                     "Observer",
                     "Handle event token=" << event.subscription << " value=" << event.value);
        queued_.fetch_sub(1);
        std::lock_guard<std::mutex> lock(mutex_);
        if (active_ && event.subscription == token_) {
            if (values_.size() >= 64)
                values_.pop_front();
            values_.push_back(event.value);
            cv_.notify_all();
        }
    }
    ipc::EndpointId provider_;
    std::mutex mutex_;
    std::condition_variable cv_;
    bool active_ = true;
    std::uint64_t token_ = 0;
    std::deque<demo::Event> early_;
    std::deque<std::int32_t> values_;
    std::atomic<std::size_t> queued_{0};
};
} // namespace
int main(int argc, char** argv) {
    try {
        ipc::log::Config logConfig;
        logConfig.service = "service_a";
        ipc::log::Logger::instance().configure(logConfig);
        IPC_LOG_INFO("app", "Main", "Process started");
        const auto raw = argc > 1 ? std::stoul(argv[1]) : 9000;
        if (raw > 65535)
            throw std::invalid_argument("invalid port");
        const auto mode = argc > 2 ? std::string(argv[2]) : "--test";
        const auto name = argc > 3 ? std::string(argv[3]) : "demo.a";
        demo::Process process;
        Loop loop;
        std::shared_ptr<Observer> observer;
        struct Guard {
            demo::Process& p;
            Loop& l;
            ~Guard() {
                p.stop();
                l.stop();
            }
        } guard{process, loop};
        process.endpoint
            ->bind(demo::serviceA,
                   std::make_shared<ipc::rpc::Stub>(std::make_shared<Service>(),
                                                    process.business.get_executor()))
            .get()
            .value();
        demo::connect(process, static_cast<unsigned short>(raw), demo::serviceA, name);
        const auto address = demo::resolve(process, "demo.b");
        demo::Proxy service(process.endpoint, address);
        if (mode == "--count") {
            std::cout << "COUNT " << service.subscriberCount() << std::endl;
            return 0;
        }
        require(service.add(20, 22) == 42, "add failed");
        require(service.callPeer(99) == 99, "reverse API through Driver failed");
        observer = std::make_shared<Observer>(loop.looper, address.endpoint);
        std::weak_ptr<Observer> weak = observer;
        process.endpoint
            ->setEventHandler(process.business.get_executor(),
                              [weak](const ipc::ProtocolMessage& event) {
                                  if (auto observer = weak.lock())
                                      observer->receive(event);
                              })
            .get()
            .value();
        const auto token = service.subscribe();
        observer->activate(token);
        require(service.set(42) == 42 && observer->wait(42), "event did not reach Handler/Looper");
        if (mode == "--linger") {
            std::promise<void> stopped;
            auto future = stopped.get_future();
            asio::signal_set signals(process.io, SIGINT, SIGTERM);
            signals.async_wait([&](auto ec, int) {
                if (!ec)
                    stopped.set_value();
            });
            std::cout << "SUBSCRIBED " << token << std::endl;
            future.get();
        }
        observer->deactivate();
        require(service.unsubscribe(token), "unsubscribe failed");
        if (mode == "--test")
            require(service.subscriberCount() == 0, "subscription leaked after unsubscribe");
        require(service.set(43) == 43, "set after unsubscribe failed");
        std::cout << "PASS service_a API/reverse-API/event/Handler/unsubscribe" << std::endl;
        return 0;
    } catch (const std::exception& error) {
        IPC_LOG_ERROR("app", "Main", error.what());
        std::cerr << "service_a: " << error.what() << '\n';
        return 1;
    }
}
