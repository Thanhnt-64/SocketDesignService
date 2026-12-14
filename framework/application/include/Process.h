#pragma once
#include "Proxy.h"
#include "Looper.h"
#include <thread>
#include <map>
#include <tuple>
#include <csignal>
#include "Handler.h"

namespace ipc::rpc {
// One Driver session per process. Lifecycle operations belong to the owner thread.
// Services and proxies borrow the process and must finish before its destruction.
class Process final {
  public:
    Process();
    ~Process();
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;

    void bind(ServiceId, std::shared_ptr<IService>);
    void start(unsigned short port, ServiceId, const std::string& name);
    void publish(unsigned short port, ServiceId, const std::string&, std::shared_ptr<IService>);
    void unregisterService(ServiceId);
    void waitForSignal();
    // Request disconnection without waiting for running service methods.
    void disconnect() { endpoint_->close(); }
    void stop();
    EndpointId identity() const { return endpoint_->identity(); }
    ServiceAddress resolve(const std::string& name) const;
    Proxy remote(ServiceAddress address) const {
        if (stopped_)
            throw std::logic_error("Process stopped");
        return Proxy(endpoint_, address);
    }
    std::future<Result<void>> notify(ServiceAddress, OperationId, Bytes);
    void onEvent(Endpoint::EventHandler);
    void onDisconnect(std::function<void(EndpointId)>);
    void listen(EndpointId, ServiceId, OperationId, std::function<void(const Bytes&)>);
    using DeathToken = std::uint64_t;
    DeathToken linkToDeath(EndpointId, std::function<void()>);
    void unlinkToDeath(EndpointId, DeathToken);
    void clearEvents();

    // Handler messages contain raw targets. Retain them until the loop has joined.
    template<class T, class... Args>
    std::shared_ptr<T> makeHandler(Args&&... args) {
        if (stopped_)
            throw std::logic_error("Process stopped");
        auto handler = std::make_shared<T>(looper_, std::forward<Args>(args)...);
        handlers_.push_back(handler);
        if (!loop_.joinable())
            loop_ = std::thread([this] { looper_.loop(); });
        return handler;
    }

  private:
    void registerService(ServiceId, const std::string& name);
    void dispatch(const ProtocolMessage&);
    using EventKey = std::tuple<EndpointId, ServiceId, OperationId>;
    std::mutex mutex_;
    std::map<EventKey, std::function<void(const Bytes&)>> listeners_;
    using DeathCallbacks = std::map<DeathToken, std::function<void()>>;
    std::map<EndpointId, DeathCallbacks> deaths_;
    DeathToken nextDeath_ = 1;
    Endpoint::EventHandler fallback_;
    std::function<void(EndpointId)> disconnected_;
    asio::io_context io_;
    asio::executor_work_guard<asio::io_context::executor_type> work_{io_.get_executor()};
    asio::thread_pool business_{2};
    Endpoint::Ptr endpoint_ = Endpoint::create(io_);
    asio::signal_set signals_{io_, SIGINT, SIGTERM};
    std::promise<void> signal_;
    unsigned short port_ = 0;
    bool started_ = false;
    asio::thread_pool workers_{2};
    Looper looper_;
    std::vector<std::shared_ptr<Handler>> handlers_;
    std::thread loop_;
    std::atomic<bool> stopped_{false};
};
} // namespace ipc::rpc
