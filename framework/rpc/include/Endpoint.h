#pragma once
#include "ControlCodec.h"
#include "Error.h"
#include "MessageProtocol.h"
#include "Stub.h"
#include "TcpConnection.h"
#include <future>
#include <unordered_map>

namespace ipc::rpc {
struct Limits {
    std::size_t maxPendingCalls = 256;
    std::size_t maxPendingBytes = 4 * 1024 * 1024;
    std::size_t maxInboundFrames = 256;
    std::size_t maxInboundBytes = 4 * 1024 * 1024;
};

class Endpoint : public std::enable_shared_from_this<Endpoint> {
public:
    using Ptr = std::shared_ptr<Endpoint>;
    // Start unassigned (0); first call must Register with Driver. Its validated
    // response binds the session identity; the application cannot choose its own ID.
    static Ptr create(asio::io_context&, Limits = {}, TransportLimits = {});
    ~Endpoint();
    std::future<void> connect(asio::ip::tcp::endpoint driver);
    std::future<void> bind(ServiceId, std::shared_ptr<Stub>);
    std::future<void> unbind(ServiceId);
    std::future<Bytes> asyncCall(ServiceAddress, OperationId, Bytes,
                                 std::chrono::milliseconds timeout = std::chrono::seconds(5));
    Bytes call(ServiceAddress, OperationId, Bytes,
               std::chrono::milliseconds timeout = std::chrono::seconds(5));
    void close();
    EndpointId identity() const noexcept { return identity_.load(); }

private:
    enum class State { Idle, Connecting, Running, Closed };
    struct Pending {
        ServiceAddress expected;
        OperationId operation;
        std::shared_ptr<std::promise<Bytes>> promise;
        std::shared_ptr<asio::steady_timer> timer;
        std::size_t bytes;
        ServiceId bootstrapService;
    };
    Endpoint(asio::io_context&, Limits, TransportLimits);
    void enqueue(Bytes);
    void rejectInput();
    void receive(Bytes);
    void request(ProtocolMessage);
    void respond(ProtocolMessage, Reply);
    void complete(RequestId, std::exception_ptr, Bytes = {});
    void shutdown(std::exception_ptr);

    asio::io_context& io_;
    asio::strand<asio::io_context::executor_type> strand_;
    std::atomic<EndpointId> identity_{0};
    bool initializing_ = false;
    const Limits limits_;
    const TransportLimits transportLimits_;
    State state_ = State::Idle;
    TcpConnection::Ptr connection_;
    std::shared_ptr<std::promise<void>> connecting_;
    RequestId nextRequest_ = 1;
    std::unordered_map<RequestId, Pending> pending_;
    std::unordered_map<ServiceId, std::shared_ptr<Stub>> services_;
    // Reservations include calls posted to strand but not yet in pending_.
    std::atomic<std::size_t> reservedCalls_{0};
    std::atomic<std::size_t> reservedBytes_{0};
    std::atomic<std::size_t> inboundFrames_{0};
    std::atomic<std::size_t> inboundBytes_{0};
    std::atomic<bool> inputOverloaded_{false};
};
} // namespace ipc::rpc
