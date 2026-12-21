#include "ServiceA.h"
#include "ServiceBApi.h"
#include <iostream>

namespace demo::a {
namespace {
void require(bool value, const char* text) {
    if (!value)
        throw std::runtime_error(text);
}
} // namespace

ServiceA::ServiceA(ipc::rpc::Binder binder)
    : binder_(binder), worker_([this] { looper_.loop(); }) {}

ServiceA::~ServiceA() {
    listener_->deactivate();
    // Queued messages reference their Handler. Drain before destroying either.
    looper_.quit();
    worker_.join();
}

ipc::rpc::Result<std::int32_t> ServiceA::ping(std::int32_t value) {
    pingHandler_.post(value);
    return value;
}

void ServiceA::DiscoveryHandler::waitForRetry() {
    std::unique_lock<std::mutex> lock(mutex_);
    due_ = false;
    if (!sendMessageDelayed(1, std::chrono::milliseconds(200)))
        throw std::logic_error("discovery Looper stopped");
    ready_.wait(lock, [this] { return due_; });
}

void ServiceA::DiscoveryHandler::handleMessage(const Message&) {
    std::lock_guard<std::mutex> lock(mutex_);
    due_ = true;
    ready_.notify_one();
}

void ServiceA::run(const std::string& mode) {
    std::shared_ptr<b::Proxy> service;
    bool announced = false;
    while (!binder_.stopRequested()) {
        auto lookup = binder_.tryGetService<b::Api>();
        if (lookup.ok()) {
            service = lookup.value();
            break;
        }
        const auto& error = *lookup.error();
        if (error.code != ipc::rpc::ErrorCode::Remote || error.status != ipc::Status::NotFound)
            error.raise();
        if (!announced) {
            std::cout << "WAITING " << b::name << std::endl;
            announced = true;
        }
        discovery_.waitForRetry();
    }
    if (!service || binder_.stopRequested())
        return;

    // The demo command reports failed operations through runService.
    if (mode == "--count") {
        std::cout << "COUNT " << service->subscriberCount().value() << std::endl;
        return;
    }
    require(service->add(20, 22).value() == 42, "add failed");
    require(service->callPeer(99).value() == 99 && pingHandler_.waitFor(99), "reverse API failed");

    const auto token = service->registerListener(listener_).value();
    try {
        listener_->activate(token);
        require(service->set(42).value() == 42 && changeHandler_.waitFor(42), "event dispatch failed");
        if (mode == "--linger") {
            std::cout << "SUBSCRIBED " << token << std::endl;
            binder_.waitForSignal();
        }
    } catch (...) {
        listener_->deactivate();
        (void)service->unregisterListener(token); // Preserve the original error.
        throw;
    }
    listener_->deactivate();
    require(service->unregisterListener(token).value(), "unsubscribe failed");
    if (mode == "--test")
        require(service->subscriberCount().value() == 0, "subscription leaked after unsubscribe");
    require(service->set(43).value() == 43, "set after unsubscribe failed");
    std::cout << "PASS service_a API/reverse-API/event/Handler/unsubscribe" << std::endl;
}
} // namespace demo::a
