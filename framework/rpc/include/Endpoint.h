#pragma once
#include "ControlCodec.h"
#include "Result.h"
#include "MessageProtocol.h"
#include "Stub.h"
#include "TcpConnection.h"
#include <future>
#include <optional>
#include <unordered_map>

namespace ipc::rpc {
struct Limits {
    std::size_t maxPendingCalls = 256;
    std::size_t maxPendingBytes = 4 * 1024 * 1024;
    std::size_t maxInboundFrames = 256;
    std::size_t maxInboundBytes = 4 * 1024 * 1024;
    std::size_t maxQueuedEvents = 128;
    std::size_t maxEventBytes = 4 * 1024 * 1024;
};

class Endpoint : public std::enable_shared_from_this<Endpoint> {
  public:
    using Ptr = std::shared_ptr<Endpoint>;
    // Start unassigned (0); first call must Register with Driver. Its validated
    // response binds the session identity; the application cannot choose its own ID.
    static Ptr create(asio::io_context&, Limits = {}, TransportLimits = {});
    ~Endpoint();
    std::future<Result<void>> connect(asio::ip::tcp::endpoint driver);
    std::future<Result<void>> bind(ServiceId, std::shared_ptr<Stub>);
    std::future<Result<void>> unbind(ServiceId);
    std::future<Result<Bytes>>
    asyncCall(ServiceAddress,
              OperationId,
              Bytes,
              std::chrono::milliseconds timeout = std::chrono::seconds(5));
    Bytes call(ServiceAddress,
               OperationId,
               Bytes,
               std::chrono::milliseconds timeout = std::chrono::seconds(5));
    using EventHandler = std::function<void(const ProtocolMessage&)>;
    std::future<Result<void>> setEventHandler(asio::any_io_executor, EventHandler);
    std::future<Result<void>> clearEventHandler();
    // Written to Driver connection, not an acknowledgment from the subscriber.
    std::future<Result<void>> notify(ServiceAddress, OperationId, Bytes);
    void close();
    EndpointId identity() const noexcept {
        return identity_.load();
    }

  private:
    enum class State { Idle, Connecting, Running, Closed };
    struct Pending {
        ServiceAddress expected;
        OperationId operation;
        std::shared_ptr<std::promise<Result<Bytes>>> promise;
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
    void event(ProtocolMessage);
    void complete(RequestId, std::optional<Failure>, Bytes = {});
    void shutdown(std::optional<Failure>);

    asio::io_context& io_;
    asio::strand<asio::io_context::executor_type> strand_;
    std::atomic<EndpointId> identity_{0};
    bool initializing_ = false;
    const Limits limits_;
    const TransportLimits transportLimits_;
    State state_ = State::Idle;
    TcpConnection::Ptr connection_;
    std::shared_ptr<std::promise<Result<void>>> connecting_;
    RequestId nextRequest_ = 1;
    std::unordered_map<RequestId, Pending> pending_;
    std::unordered_map<ServiceId, std::shared_ptr<Stub>> services_;
    // Reservations include calls posted to strand but not yet in pending_.
    std::atomic<std::size_t> reservedCalls_{0};
    std::atomic<std::size_t> reservedBytes_{0};
    std::atomic<std::size_t> inboundFrames_{0};
    std::atomic<std::size_t> inboundBytes_{0};
    std::atomic<bool> inputOverloaded_{false};
    struct EventSlot {
        EventSlot(asio::any_io_executor executor, EventHandler callback)
            : executor(asio::make_strand(executor)), callback(std::move(callback)) {
        }
        asio::strand<asio::any_io_executor> executor;
        EventHandler callback;
        std::atomic<bool> active{true};
        std::atomic<std::size_t> frames{0}, bytes{0};
    };
    std::shared_ptr<EventSlot> event_;
    std::atomic<std::size_t> outgoingEvents_{0}, outgoingEventBytes_{0};
};
} // namespace ipc::rpc
