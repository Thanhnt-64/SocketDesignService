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

std::int32_t ServiceA::ping(std::int32_t value) {
    pingHandler_.post(value);
    return value;
}

void ServiceA::run(const std::string& mode) {
    auto service = binder_.getService<b::Api>();
    if (mode == "--count") {
        std::cout << "COUNT " << service.subscriberCount() << std::endl;
        return;
    }
    require(service.add(20, 22) == 42, "add failed");
    require(service.callPeer(99) == 99 && pingHandler_.waitFor(99), "reverse API failed");

    const auto token = service.registerListener(listener_);
    try {
        listener_->activate(token);
        require(service.set(42) == 42 && changeHandler_.waitFor(42), "event dispatch failed");
        if (mode == "--linger") {
            std::cout << "SUBSCRIBED " << token << std::endl;
            binder_.waitForSignal();
        }
    } catch (...) {
        listener_->deactivate();
        try {
            service.unregisterListener(token);
        } catch (...) {
            // Preserve the original error if the provider has disconnected.
        }
        throw;
    }
    listener_->deactivate();
    require(service.unregisterListener(token), "unsubscribe failed");
    if (mode == "--test")
        require(service.subscriberCount() == 0, "subscription leaked after unsubscribe");
    require(service.set(43) == 43, "set after unsubscribe failed");
    std::cout << "PASS service_a API/reverse-API/event/Handler/unsubscribe" << std::endl;
}
} // namespace demo::a
