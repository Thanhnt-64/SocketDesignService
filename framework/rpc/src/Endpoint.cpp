#include "Endpoint.h"
#include "MessageLog.h"
#include <limits>

namespace ipc::rpc {
namespace {
Failure failure(ErrorCode code, const char* message, std::error_code ec = {}) {
    return Failure{code, message, Status::Ok, ec, {}};
}
} // namespace
Endpoint::Endpoint(asio::io_context& io, Limits limits, TransportLimits transport)
    : io_(io), strand_(asio::make_strand(io)), limits_(limits), transportLimits_(transport) {
    if (!limits.maxPendingCalls || !limits.maxPendingBytes || !limits.maxInboundFrames ||
        limits.maxInboundBytes < FrameCodec::headerSize || !limits.maxQueuedEvents ||
        limits.maxEventBytes < FrameCodec::headerSize ||
        transport.maxFrameBytes < FrameCodec::headerSize ||
        transport.maxFrameBytes > FrameCodec::maxWireSize ||
        transport.maxQueuedBytes < FrameCodec::headerSize || transport.connectTimeout.count() <= 0)
        throw std::invalid_argument("Endpoint requires positive valid limits");
}
Endpoint::Ptr Endpoint::create(asio::io_context& io, Limits limits, TransportLimits transport) {
    return Ptr(new Endpoint(io, limits, transport));
}
Endpoint::~Endpoint() {
    // No handler can be mutating Endpoint state after the last strong owner is
    // gone. Timer/network callbacks hold weak references; submitted work holds self.
    auto error = failure(ErrorCode::Closed, "Endpoint destroyed");
    if (connecting_)
        connecting_->set_value(error);
    for (auto& entry : pending_) {
        entry.second.timer->cancel();
        entry.second.promise->set_value(error);
    }
    if (event_)
        event_->active = false;
    if (connection_)
        connection_->close();
}
std::future<Result<void>> Endpoint::connect(asio::ip::tcp::endpoint address) {
    auto promise = std::make_shared<std::promise<Result<void>>>();
    auto future = promise->get_future();
    asio::post(strand_, [self = shared_from_this(), address, promise] {
        if (self->state_ != State::Idle) {
            promise->set_value(failure(ErrorCode::Closed, "Endpoint connect is single-use"));
            return;
        }
        IPC_LOG_INFO("rpc", "Endpoint", "Connecting to Driver port=" << address.port());
        self->state_ = State::Connecting;
        self->connecting_ = promise;
        std::weak_ptr<Endpoint> weak = self;
        self->connection_ = TcpConnection::create(
            self->io_,
            {[weak](auto, Bytes bytes) {
                 if (auto owner = weak.lock())
                     owner->enqueue(std::move(bytes));
             },
             [weak](auto, std::error_code ec) {
                 if (auto owner = weak.lock())
                     asio::post(owner->strand_, [owner, ec] {
                         owner->shutdown(
                             failure(ErrorCode::Disconnected, "Driver connection closed", ec));
                     });
             }},
            self->transportLimits_);
        self->connection_->asyncConnect(address, [weak](std::error_code ec) {
            if (auto owner = weak.lock())
                asio::post(owner->strand_, [owner, ec] {
                    if (owner->state_ != State::Connecting)
                        return;
                    if (ec) {
                        owner->shutdown(failure(ErrorCode::Disconnected, "connect failed", ec));
                        return;
                    }
                    owner->state_ = State::Running;
                    auto done = std::move(owner->connecting_);
                    done->set_value(Result<void>{});
                });
        });
    });
    return future;
}
std::future<Result<void>> Endpoint::bind(ServiceId id, std::shared_ptr<Stub> stub) {
    auto promise = std::make_shared<std::promise<Result<void>>>();
    auto future = promise->get_future();
    asio::post(strand_, [self = shared_from_this(), id, stub = std::move(stub), promise]() mutable {
        if (!id || !stub || self->state_ == State::Closed || self->services_.count(id)) {
            promise->set_value(
                failure(ErrorCode::InvalidArgument, "invalid/duplicate local service"));
            return;
        }
        IPC_LOG_INFO("rpc", "Endpoint", "Bind local service=" << id);
        self->services_.emplace(id, std::move(stub));
        promise->set_value(Result<void>{});
    });
    return future;
}
std::future<Result<void>> Endpoint::unbind(ServiceId id) {
    auto promise = std::make_shared<std::promise<Result<void>>>();
    auto future = promise->get_future();
    asio::post(strand_, [self = shared_from_this(), id, promise] {
        self->services_.erase(id);
        promise->set_value(Result<void>{}); // Already dispatched calls retain their Stub.
    });
    return future;
}
std::future<Result<Bytes>> Endpoint::asyncCall(ServiceAddress address,
                                               OperationId operation,
                                               Bytes payload,
                                               std::chrono::milliseconds timeout) {
    auto promise = std::make_shared<std::promise<Result<Bytes>>>();
    auto future = promise->get_future();
    const auto size = payload.size();
    if (timeout.count() <= 0 || (!address.endpoint && address.service) ||
        (address.endpoint && !address.service) ||
        size > FrameCodec::maxWireSize - FrameCodec::headerSize) {
        promise->set_value(failure(ErrorCode::InvalidArgument, "invalid call arguments"));
        return future;
    }
    auto calls = reservedCalls_.load();
    do {
        if (calls >= limits_.maxPendingCalls) {
            promise->set_value(failure(ErrorCode::ResourceLimit, "pending call limit"));
            return future;
        }
    } while (!reservedCalls_.compare_exchange_weak(calls, calls + 1));
    auto bytes = reservedBytes_.load();
    do {
        if (size > limits_.maxPendingBytes || bytes > limits_.maxPendingBytes - size) {
            reservedCalls_.fetch_sub(1);
            promise->set_value(failure(ErrorCode::ResourceLimit, "pending byte limit"));
            return future;
        }
    } while (!reservedBytes_.compare_exchange_weak(bytes, bytes + size));
    const auto now = std::chrono::steady_clock::now();
    // Reject timeout values whose conversion/addition could overflow steady_clock.
    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::time_point::max() - now);
    if (timeout > remaining) {
        reservedCalls_.fetch_sub(1);
        reservedBytes_.fetch_sub(size);
        promise->set_value(failure(ErrorCode::InvalidArgument, "timeout overflow"));
        return future;
    }
    const auto deadline = now + timeout;
    asio::post(
        strand_,
        [self = shared_from_this(),
         address,
         operation,
         payload = std::move(payload),
         promise,
         size,
         deadline]() mutable {
            if (self->state_ != State::Running || !self->nextRequest_) {
                self->reservedCalls_.fetch_sub(1);
                self->reservedBytes_.fetch_sub(size);
                promise->set_value(
                    failure(ErrorCode::Closed, "Endpoint not connected or IDs exhausted"));
                return;
            }
            if (deadline <= std::chrono::steady_clock::now()) {
                self->reservedCalls_.fetch_sub(1);
                self->reservedBytes_.fetch_sub(size);
                promise->set_value(failure(ErrorCode::Timeout, "deadline expired before send"));
                return;
            }
            ServiceId bootstrapService = 0;
            if (!self->identity()) {
                try {
                    if (address.endpoint != driverEndpoint || address.service != driverService ||
                        operation != static_cast<OperationId>(DriverOperation::Register) ||
                        self->initializing_)
                        throw std::invalid_argument(
                            "first call must register this session with Driver");
                    bootstrapService = ControlCodec::decodeRegistration(payload).service;
                } catch (const std::invalid_argument&) {
                    self->reservedCalls_.fetch_sub(1);
                    self->reservedBytes_.fetch_sub(size);
                    promise->set_value(
                        failure(ErrorCode::InvalidArgument, "session not registered"));
                    return;
                }
                self->initializing_ = true;
            }
            const auto id = self->nextRequest_++;
            auto timer = std::make_shared<asio::steady_timer>(self->strand_, deadline);
            self->pending_.emplace(
                id, Pending{address, operation, promise, timer, size, bootstrapService});
            std::weak_ptr<Endpoint> weak = self;
            timer->async_wait([weak, id](std::error_code ec) {
                if (!ec)
                    if (auto owner = weak.lock())
                        owner->complete(id, failure(ErrorCode::Timeout, "RPC deadline expired"));
            });
            ProtocolMessage message;
            message.source = self->identity();
            message.destination = address.endpoint;
            message.service = address.service;
            message.operation = operation;
            message.request = id;
            message.payload = std::move(payload);
            IPC_LOG_DEBUG_CTX("rpc",
                              "Endpoint",
                              logTrace(message),
                              "Request submitted bytes=" << message.payload.size());
            self->connection_->asyncSend(
                MessageProtocol::encode(message), [weak, id](std::error_code ec) {
                    if (ec)
                        if (auto owner = weak.lock())
                            asio::post(owner->strand_, [owner, id, ec] {
                                const auto code = ec == asio::error::no_buffer_space
                                    ? ErrorCode::ResourceLimit
                                    : ErrorCode::Disconnected;
                                owner->complete(id, failure(code, "request write failed", ec));
                            });
                });
        });
    return future;
}
Bytes Endpoint::call(ServiceAddress address,
                     OperationId operation,
                     Bytes payload,
                     std::chrono::milliseconds timeout) {
    if (io_.get_executor().running_in_this_thread())
        throw Error(ErrorCode::WouldBlock, "blocking RPC forbidden on Endpoint I/O context");
    return asyncCall(address, operation, std::move(payload), timeout).get().value();
}
void Endpoint::complete(RequestId id, std::optional<Failure> error, Bytes payload) {
    auto found = pending_.find(id);
    if (found == pending_.end())
        return;
    const log::Trace trace{identity(),
                           id,
                           identity(),
                           found->second.expected.endpoint,
                           found->second.expected.service,
                           found->second.operation};
    if (error) {
        IPC_LOG_WARN_CTX("rpc", "Endpoint", trace, "Call failed: " << error->message);
    } else {
        IPC_LOG_DEBUG_CTX("rpc", "Endpoint", trace, "Call completed");
    }
    auto pending = std::move(found->second);
    pending_.erase(found);
    pending.timer->cancel();
    reservedCalls_.fetch_sub(1);
    reservedBytes_.fetch_sub(pending.bytes);
    if (pending.bootstrapService)
        initializing_ = false;
    if (error)
        pending.promise->set_value(*error);
    else
        pending.promise->set_value(std::move(payload));
    // Failed/ambiguous bootstrap must not reuse a potentially registered session.
    if (error && pending.bootstrapService && state_ != State::Closed)
        shutdown(error);
}
void Endpoint::rejectInput() {
    if (inputOverloaded_.exchange(true))
        return;
    asio::post(strand_, [self = shared_from_this()] {
        self->shutdown(failure(ErrorCode::ResourceLimit, "RPC input queue overloaded"));
    });
}
void Endpoint::enqueue(Bytes bytes) {
    if (inputOverloaded_.load())
        return;
    auto frames = inboundFrames_.load();
    do {
        if (frames >= limits_.maxInboundFrames) {
            rejectInput();
            return;
        }
    } while (!inboundFrames_.compare_exchange_weak(frames, frames + 1));
    const auto size = bytes.size();
    auto reserved = inboundBytes_.load();
    do {
        if (size > limits_.maxInboundBytes || reserved > limits_.maxInboundBytes - size) {
            inboundFrames_.fetch_sub(1);
            rejectInput();
            return;
        }
    } while (!inboundBytes_.compare_exchange_weak(reserved, reserved + size));
    asio::post(strand_, [self = shared_from_this(), bytes = std::move(bytes), size]() mutable {
        self->inboundFrames_.fetch_sub(1);
        self->inboundBytes_.fetch_sub(size);
        self->receive(std::move(bytes));
    });
}
void Endpoint::receive(Bytes frame) {
    if (state_ != State::Running)
        return;
    ProtocolMessage message;
    try {
        message = MessageProtocol::decode(frame);
        IPC_LOG_DEBUG_CTX("rpc",
                          "Endpoint",
                          logTrace(message),
                          "Dispatch incoming type=" << static_cast<int>(message.type));
    } catch (const std::invalid_argument&) {
        shutdown(failure(ErrorCode::Disconnected, "invalid protocol message from Driver"));
        return;
    }
    if (message.type == MessageType::Request) {
        if (identity() && message.destination == identity())
            request(std::move(message));
        return;
    }
    if (message.type == MessageType::Event) {
        if (identity() && message.destination == identity())
            event(std::move(message));
        return;
    }
    auto found = pending_.find(message.request);
    if (found == pending_.end())
        return; // Late/unknown response.
    const auto& expected = found->second;
    if ((!expected.bootstrapService && message.destination != identity()) ||
        message.service != expected.expected.service || message.operation != expected.operation ||
        (message.source != expected.expected.endpoint &&
         !(message.type == MessageType::Error && message.source == driverEndpoint)))
        return;
    if (expected.bootstrapService && message.type == MessageType::Response) {
        try {
            const auto address = ControlCodec::decodeAddress(message.payload);
            if (address.service != expected.bootstrapService ||
                message.destination != address.endpoint)
                throw std::invalid_argument("invalid Driver registration reply");
            IPC_LOG_INFO("rpc", "Endpoint", "Driver assigned endpoint=" << address.endpoint);
            identity_.store(address.endpoint);
        } catch (const std::invalid_argument&) {
            shutdown(failure(ErrorCode::Disconnected, "invalid Driver registration reply"));
            return;
        }
    }
    if (message.type == MessageType::Error)
        complete(message.request,
                 Failure{ErrorCode::Remote,
                         "remote RPC error",
                         message.status,
                         {},
                         std::move(message.payload)});
    else
        complete(message.request, {}, std::move(message.payload));
}
void Endpoint::request(ProtocolMessage message) {
    auto found = services_.find(message.service);
    if (found == services_.end()) {
        respond(std::move(message), {Status::NotFound, {}});
        return;
    }
    const auto context = Context{message.source, message.request, identity(), message.service};
    auto stub = found->second;
    std::weak_ptr<Endpoint> weak = shared_from_this();
    const auto operation = message.operation;
    // Payload is moved to the service executor; retain only envelope for the response.
    auto payload = std::move(message.payload);
    stub->asyncInvoke(context,
                      operation,
                      std::move(payload),
                      [weak, message = std::move(message)](Reply reply) mutable {
                          if (auto self = weak.lock())
                              asio::post(self->strand_,
                                         [self,
                                          message = std::move(message),
                                          reply = std::move(reply)]() mutable {
                                             self->respond(std::move(message), std::move(reply));
                                         });
                      });
}
void Endpoint::respond(ProtocolMessage request, Reply reply) {
    IPC_LOG_DEBUG_CTX("rpc",
                      "Endpoint",
                      logTrace(request),
                      "Sending reply status=" << static_cast<int>(reply.status));
    if (state_ != State::Running)
        return;
    ProtocolMessage response;
    response.type = reply.status == Status::Ok ? MessageType::Response : MessageType::Error;
    response.source = identity();
    response.destination = request.source;
    response.service = request.service;
    response.operation = request.operation;
    response.request = request.request;
    response.status = reply.status;
    response.payload = std::move(reply.payload);
    Bytes frame;
    try {
        frame = MessageProtocol::encode(response);
    } catch (const std::invalid_argument&) {
        response.type = MessageType::Error;
        response.status = Status::InternalError;
        response.payload.clear();
        frame = MessageProtocol::encode(response);
    }
    // If a response cannot be written, close rather than silently lose an accepted request.
    std::weak_ptr<Endpoint> weak = shared_from_this();
    connection_->asyncSend(std::move(frame), [weak](std::error_code ec) {
        if (ec)
            if (auto owner = weak.lock())
                asio::post(owner->strand_, [owner, ec] {
                    owner->shutdown(failure(ErrorCode::Disconnected, "response write failed", ec));
                });
    });
}
std::future<Result<void>> Endpoint::setEventHandler(asio::any_io_executor executor,
                                                    EventHandler handler) {
    auto promise = std::make_shared<std::promise<Result<void>>>();
    auto future = promise->get_future();
    if (!handler) {
        promise->set_value(failure(ErrorCode::InvalidArgument, "empty event handler"));
        return future;
    }
    auto slot = std::make_shared<EventSlot>(executor, std::move(handler));
    asio::post(strand_, [self = shared_from_this(), slot, promise] {
        if (self->state_ == State::Closed) {
            promise->set_value(failure(ErrorCode::Closed, "Endpoint closed"));
            return;
        }
        if (self->event_)
            self->event_->active = false;
        self->event_ = slot;
        promise->set_value(Result<void>{});
    });
    return future;
}
std::future<Result<void>> Endpoint::clearEventHandler() {
    auto promise = std::make_shared<std::promise<Result<void>>>();
    auto future = promise->get_future();
    asio::post(strand_, [self = shared_from_this(), promise] {
        if (self->event_)
            self->event_->active = false;
        self->event_.reset();
        promise->set_value(Result<void>{});
    });
    return future;
}
std::future<Result<void>>
Endpoint::notify(ServiceAddress destination, OperationId operation, Bytes payload) {
    auto promise = std::make_shared<std::promise<Result<void>>>();
    auto future = promise->get_future();
    if (!destination.endpoint || !destination.service ||
        payload.size() > FrameCodec::maxWireSize - FrameCodec::headerSize) {
        promise->set_value(failure(ErrorCode::InvalidArgument, "invalid event"));
        return future;
    }
    const auto size = payload.size() + FrameCodec::headerSize;
    auto count = outgoingEvents_.load();
    do {
        if (count >= limits_.maxQueuedEvents) {
            promise->set_value(failure(ErrorCode::ResourceLimit, "outgoing event limit"));
            return future;
        }
    } while (!outgoingEvents_.compare_exchange_weak(count, count + 1));
    auto bytes = outgoingEventBytes_.load();
    do {
        if (size > limits_.maxEventBytes || bytes > limits_.maxEventBytes - size) {
            outgoingEvents_.fetch_sub(1);
            promise->set_value(failure(ErrorCode::ResourceLimit, "outgoing event byte limit"));
            return future;
        }
    } while (!outgoingEventBytes_.compare_exchange_weak(bytes, bytes + size));
    asio::post(strand_,
               [self = shared_from_this(),
                destination,
                operation,
                payload = std::move(payload),
                promise,
                size]() mutable {
                   if (self->state_ != State::Running || !self->identity()) {
                       self->outgoingEvents_.fetch_sub(1);
                       self->outgoingEventBytes_.fetch_sub(size);
                       promise->set_value(failure(ErrorCode::Closed, "Endpoint not registered"));
                       return;
                   }
                   ProtocolMessage message;
                   message.type = MessageType::Event;
                   message.source = self->identity();
                   message.destination = destination.endpoint;
                   message.service = destination.service;
                   message.operation = operation;
                   message.payload = std::move(payload);
                   std::weak_ptr<Endpoint> weak = self;
                   self->connection_->asyncSend(
                       MessageProtocol::encode(message), [promise, weak, size](auto ec) {
                           if (auto self = weak.lock()) {
                               self->outgoingEvents_.fetch_sub(1);
                               self->outgoingEventBytes_.fetch_sub(size);
                           }
                           if (ec)
                               promise->set_value(failure(ec == asio::error::no_buffer_space
                                                              ? ErrorCode::ResourceLimit
                                                              : ErrorCode::Disconnected,
                                                          "event write failed",
                                                          ec));
                           else
                               promise->set_value(Result<void>{});
                       });
               });
    return future;
}
void Endpoint::event(ProtocolMessage message) {
    IPC_LOG_DEBUG_CTX("rpc", "Endpoint", logTrace(message), "Event received");
    if (!message.source) {
        if (message.service ||
            message.operation != static_cast<OperationId>(DriverOperation::PeerDisconnected))
            return;
        EndpointId peer;
        try {
            peer = ControlCodec::decodeEndpoint(message.payload);
        } catch (const std::invalid_argument&) {
            shutdown(failure(ErrorCode::Disconnected, "invalid Driver event"));
            return;
        }
        std::vector<RequestId> failed;
        for (const auto& call : pending_)
            if (call.second.expected.endpoint == peer)
                failed.push_back(call.first);
        for (auto id : failed)
            complete(id,
                     Failure{ErrorCode::Remote, "peer disconnected", Status::Unavailable, {}, {}});
    }
    auto slot = event_;
    if (!slot || !slot->active)
        return;
    const auto size = message.payload.size() + FrameCodec::headerSize;
    auto count = slot->frames.load();
    do {
        if (count >= limits_.maxQueuedEvents) {
            shutdown(failure(ErrorCode::ResourceLimit, "event queue full"));
            return;
        }
    } while (!slot->frames.compare_exchange_weak(count, count + 1));
    auto bytes = slot->bytes.load();
    do {
        if (size > limits_.maxEventBytes || bytes > limits_.maxEventBytes - size) {
            slot->frames.fetch_sub(1);
            shutdown(failure(ErrorCode::ResourceLimit, "event bytes full"));
            return;
        }
    } while (!slot->bytes.compare_exchange_weak(bytes, bytes + size));
    std::weak_ptr<Endpoint> weak = shared_from_this();
    asio::post(slot->executor, [weak, slot, message = std::move(message), size] {
        try {
            if (slot->active)
                slot->callback(message);
        } catch (...) {
            if (auto self = weak.lock())
                asio::post(self->strand_, [self] {
                    self->shutdown(failure(ErrorCode::InvalidArgument, "event callback threw"));
                });
        }
        slot->frames.fetch_sub(1);
        slot->bytes.fetch_sub(size);
    });
}
void Endpoint::shutdown(std::optional<Failure> error) {
    IPC_LOG_INFO("rpc",
                 "Endpoint",
                 "Shutdown endpoint=" << identity()
                                      << " reason=" << (error ? error->message : "closed"));
    if (state_ == State::Closed)
        return;
    state_ = State::Closed;
    if (connecting_) {
        connecting_->set_value(error.value());
        connecting_.reset();
    }
    while (!pending_.empty())
        complete(pending_.begin()->first, error);
    services_.clear();
    if (event_)
        event_->active = false;
    if (connection_)
        connection_->close();
}
void Endpoint::close() {
    asio::post(strand_, [self = shared_from_this()] {
        self->shutdown(failure(ErrorCode::Closed, "Endpoint closed"));
    });
}
} // namespace ipc::rpc
