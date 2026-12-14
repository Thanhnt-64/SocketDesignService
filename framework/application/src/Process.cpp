#include "Process.h"

namespace ipc::rpc {
Process::Process() {
    // Start both workers only after the session and its executors exist.
    try {
        for (int i = 0; i < 2; ++i)
            asio::post(workers_, [this] { io_.run(); });
    } catch (...) {
        io_.stop();
        throw;
    }
}
Process::~Process() {
    stop();
}
void Process::bind(ServiceId id, std::shared_ptr<IService> service) {
    if (stopped_)
        throw std::logic_error("Process stopped");
    endpoint_->bind(id, std::make_shared<Stub>(std::move(service), business_.get_executor()))
        .get().value();
}
void Process::start(unsigned short port, ServiceId id, const std::string& name) {
    if (stopped_ || started_)
        throw std::logic_error("Process is single-use");
    port_ = port;
    started_ = true;
    signals_.async_wait([this](asio::error_code ec, int) {
        if (!ec)
            signal_.set_value();
    });
    endpoint_->setEventHandler(business_.get_executor(),
                               [this](const ProtocolMessage& event) { dispatch(event); })
        .get().value();
    endpoint_->connect({asio::ip::address_v4::loopback(), port}).get().value();
    registerService(id, name);
}
void Process::registerService(ServiceId id, const std::string& name) {
    remote({0, 0}).call(static_cast<OperationId>(DriverOperation::Register),
                        ControlCodec::encodeRegistration({id, name}));
}
void Process::publish(unsigned short port, ServiceId id, const std::string& name,
                      std::shared_ptr<IService> service) {
    if (started_ && port != port_)
        throw std::invalid_argument("cannot change Driver on a live session");
    bind(id, std::move(service));
    try {
        if (!started_)
            start(port, id, name);
        else
            registerService(id, name);
    } catch (...) {
        endpoint_->unbind(id).get().value();
        throw;
    }
}
void Process::unregisterService(ServiceId id) {
    remote({0, 0}).call(static_cast<OperationId>(DriverOperation::Unregister),
                        ControlCodec::encodeServiceId(id));
    endpoint_->unbind(id).get().value();
}
ServiceAddress Process::resolve(const std::string& name) const {
    return ControlCodec::decodeAddress(
        remote({0, 0}).call(static_cast<OperationId>(DriverOperation::Resolve),
                            ControlCodec::encodeName(name)));
}
std::future<Result<void>> Process::notify(ServiceAddress address, OperationId op, Bytes data) {
    if (stopped_)
        throw std::logic_error("Process stopped");
    return endpoint_->notify(address, op, std::move(data));
}
void Process::onEvent(Endpoint::EventHandler handler) {
    std::lock_guard<std::mutex> lock(mutex_);
    fallback_ = std::move(handler);
}
void Process::onDisconnect(std::function<void(EndpointId)> handler) {
    std::lock_guard<std::mutex> lock(mutex_);
    disconnected_ = std::move(handler);
}
void Process::listen(EndpointId peer, ServiceId service, OperationId operation,
                     std::function<void(const Bytes&)> handler) {
    std::lock_guard<std::mutex> lock(mutex_);
    const EventKey key{peer, service, operation};
    if (handler)
        listeners_[key] = std::move(handler);
    else
        listeners_.erase(key);
}
Process::DeathToken Process::linkToDeath(EndpointId peer, std::function<void()> callback) {
    if (!callback)
        throw std::invalid_argument("missing death callback");
    std::lock_guard<std::mutex> lock(mutex_);
    const auto token = nextDeath_++;
    deaths_[peer].emplace(token, std::move(callback));
    return token;
}
void Process::unlinkToDeath(EndpointId peer, DeathToken token) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = deaths_.find(peer);
    if (it != deaths_.end() && it->second.erase(token) && it->second.empty())
        deaths_.erase(it);
}
void Process::dispatch(const ProtocolMessage& event) {
    // Snapshot callbacks before entering application code. A callback may
    // register another listener or make a synchronous reverse RPC.
    if (!event.source && !event.service &&
        event.operation == static_cast<OperationId>(DriverOperation::PeerDisconnected)) {
        const auto peer = ControlCodec::decodeEndpoint(event.payload);
        std::unique_lock<std::mutex> lock(mutex_);
        auto handler = disconnected_;
        auto callbacks = deaths_.extract(peer);
        auto it = listeners_.lower_bound({peer, 0, 0});
        while (it != listeners_.end() && std::get<0>(it->first) == peer)
            it = listeners_.erase(it);
        lock.unlock();
        if (callbacks) {
            for (auto& entry : callbacks.mapped()) {
                try {
                    entry.second();
                } catch (...) {
                    // One observer must not prevent cleanup for the others.
                }
            }
        }
        if (handler)
            handler(peer);
        return;
    }
    std::unique_lock<std::mutex> lock(mutex_);
    auto it = listeners_.find({event.source, event.service, event.operation});
    if (it != listeners_.end()) {
        auto handler = it->second;
        lock.unlock();
        handler(event.payload);
    } else {
        auto handler = fallback_;
        lock.unlock();
        if (handler)
            handler(event);
    }
}
void Process::clearEvents() {
    std::lock_guard<std::mutex> lock(mutex_);
    listeners_.clear();
    deaths_.clear();
    disconnected_ = {};
    fallback_ = {};
}
void Process::waitForSignal() {
    if (!started_ || stopped_)
        throw std::logic_error("Process is not running");
    signal_.get_future().get();
}
void Process::stop() {
    if (stopped_)
        return;
    stopped_ = true;
    asio::error_code ignored;
    signals_.cancel(ignored);
    endpoint_->close();
    // Same strand as close: no new invocations after this barrier. Keep I/O
    // running until in-flight business calls and Handler callbacks return.
    endpoint_->clearEventHandler().get().value();
    business_.join();
    clearEvents();
    if (loop_.joinable()) {
        looper_.quit();
        loop_.join();
    }
    handlers_.clear();
    work_.reset();
    workers_.join();
}
} // namespace ipc::rpc
