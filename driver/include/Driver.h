#pragma once
#include "ControlCodec.h"
#include "MessageProtocol.h"
#include "TcpListener.h"
#include <future>
#include <unordered_map>

namespace ipc {
struct DriverLimits {
    std::size_t maxSessions = 256;
    std::size_t maxServicesPerSession = 64;
    std::size_t maxRoutes = 4096;
    std::size_t maxRoutesPerCaller = 256;
    std::size_t maxInboundBytes = 8 * 1024 * 1024;
    std::size_t maxInboundFrames = 512;
    std::chrono::milliseconds handshakeTimeout{5000};
    std::chrono::milliseconds routeTimeout{30000};
};
class Driver : public std::enable_shared_from_this<Driver> {
  public:
    using Ptr = std::shared_ptr<Driver>;
    static Ptr create(asio::io_context&, asio::ip::tcp::endpoint, DriverLimits = {});
    ~Driver();
    void start();
    std::future<void> stop();
    asio::ip::tcp::endpoint localEndpoint() const {
        return listener_->localEndpoint();
    }

  private:
    struct Session {
        TcpConnection::Ptr connection;
        std::shared_ptr<asio::steady_timer> handshake;
        bool registered = false;
        std::unordered_map<ServiceId, std::string> services;
    };
    struct Key {
        EndpointId caller;
        RequestId request;
        bool operator==(const Key& k) const {
            return caller == k.caller && request == k.request;
        }
    };
    struct Hash {
        std::size_t operator()(const Key& k) const {
            return std::hash<EndpointId>{}(k.caller) ^ (std::hash<RequestId>{}(k.request) << 1);
        }
    };
    struct Route {
        ProtocolMessage envelope;
        std::chrono::steady_clock::time_point deadline;
    };
    Driver(asio::io_context&, DriverLimits);
    void accept(TcpConnection::Ptr);
    void enqueue(TcpConnection::Ptr, Bytes);
    void receive(TcpConnection::Ptr, Bytes);
    void control(EndpointId, ProtocolMessage);
    void send(EndpointId, ProtocolMessage);
    void error(const ProtocolMessage&, Status);
    void drop(EndpointId);
    void sweep();
    asio::io_context& io_;
    asio::strand<asio::io_context::executor_type> strand_;
    asio::steady_timer timer_;
    DriverLimits limits_;
    TcpListener::Ptr listener_;
    EndpointId next_ = 1;
    bool started_ = false, stopping_ = false;
    std::unordered_map<EndpointId, Session> sessions_;
    std::unordered_map<TcpConnection*, EndpointId> identities_;
    std::unordered_map<std::string, ServiceAddress> registry_;
    std::unordered_map<Key, Route, Hash> routes_;
    std::atomic<std::size_t> inputBytes_{0}, inputFrames_{0};
};
} // namespace ipc
