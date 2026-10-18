#include "Endpoint.h"
#include <limits>

namespace ipc::rpc {
namespace {
std::exception_ptr failure(ErrorCode code, const char* message, std::error_code ec = {}) {
    return std::make_exception_ptr(Error(code, message, Status::Ok, ec));
}
}
Endpoint::Endpoint(asio::io_context& io, Limits limits, TransportLimits transport)
    : io_(io), strand_(asio::make_strand(io)), limits_(limits), transportLimits_(transport) {
    if (!limits.maxPendingCalls || !limits.maxPendingBytes ||
        !limits.maxInboundFrames || limits.maxInboundBytes < FrameCodec::headerSize ||
        transport.maxFrameBytes < FrameCodec::headerSize || transport.maxFrameBytes > FrameCodec::maxWireSize ||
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
    if (connecting_) connecting_->set_exception(error);
    for (auto& entry : pending_) {
        std::error_code ignored;
        entry.second.timer->cancel(ignored);
        entry.second.promise->set_exception(error);
    }
    if (connection_) connection_->close();
}
std::future<void> Endpoint::connect(asio::ip::tcp::endpoint address) {
    auto promise = std::make_shared<std::promise<void>>();
    auto future = promise->get_future();
    asio::post(strand_, [self = shared_from_this(), address, promise] {
        if (self->state_ != State::Idle) {
            promise->set_exception(failure(ErrorCode::Closed, "Endpoint connect is single-use")); return;
        }
        self->state_ = State::Connecting;
        self->connecting_ = promise;
        std::weak_ptr<Endpoint> weak = self;
        self->connection_ = TcpConnection::create(self->io_, {
            [weak](auto, Bytes bytes) {
                if (auto owner = weak.lock()) owner->enqueue(std::move(bytes));
            },
            [weak](auto, std::error_code ec) {
                if (auto owner = weak.lock()) asio::post(owner->strand_, [owner, ec] {
                    owner->shutdown(failure(ErrorCode::Disconnected, "Driver connection closed", ec));
                });
            }
        }, self->transportLimits_);
        self->connection_->asyncConnect(address, [weak](std::error_code ec) {
            if (auto owner = weak.lock()) asio::post(owner->strand_, [owner, ec] {
                if (owner->state_ != State::Connecting) return;
                if (ec) { owner->shutdown(failure(ErrorCode::Disconnected, "connect failed", ec)); return; }
                owner->state_ = State::Running;
                auto done = std::move(owner->connecting_);
                done->set_value();
            });
        });
    });
    return future;
}
std::future<void> Endpoint::bind(ServiceId id, std::shared_ptr<Stub> stub) {
    auto promise = std::make_shared<std::promise<void>>();
    auto future = promise->get_future();
    asio::post(strand_, [self = shared_from_this(), id, stub = std::move(stub), promise]() mutable {
        if (!id || !stub || self->state_ == State::Closed || self->services_.count(id)) {
            promise->set_exception(failure(ErrorCode::InvalidArgument, "invalid/duplicate local service")); return;
        }
        self->services_.emplace(id, std::move(stub));
        promise->set_value();
    });
    return future;
}
std::future<void> Endpoint::unbind(ServiceId id) {
    auto promise = std::make_shared<std::promise<void>>();
    auto future = promise->get_future();
    asio::post(strand_, [self = shared_from_this(), id, promise] {
        self->services_.erase(id);
        promise->set_value(); // Already dispatched calls retain their Stub.
    });
    return future;
}
std::future<Bytes> Endpoint::asyncCall(ServiceAddress address, OperationId operation, Bytes payload,
                                      std::chrono::milliseconds timeout) {
    auto promise = std::make_shared<std::promise<Bytes>>();
    auto future = promise->get_future();
    const auto size = payload.size();
    if (timeout.count() <= 0 || (!address.endpoint && address.service) || (address.endpoint && !address.service) ||
        size > FrameCodec::maxWireSize - FrameCodec::headerSize) {
        promise->set_exception(failure(ErrorCode::InvalidArgument, "invalid call arguments")); return future;
    }
    auto calls = reservedCalls_.load();
    do {
        if (calls >= limits_.maxPendingCalls) {
            promise->set_exception(failure(ErrorCode::ResourceLimit, "pending call limit")); return future;
        }
    } while (!reservedCalls_.compare_exchange_weak(calls, calls + 1));
    auto bytes = reservedBytes_.load();
    do {
        if (size > limits_.maxPendingBytes || bytes > limits_.maxPendingBytes - size) {
            reservedCalls_.fetch_sub(1);
            promise->set_exception(failure(ErrorCode::ResourceLimit, "pending byte limit")); return future;
        }
    } while (!reservedBytes_.compare_exchange_weak(bytes, bytes + size));
    const auto now = std::chrono::steady_clock::now();
    // Reject timeout values whose conversion/addition could overflow steady_clock.
    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::time_point::max() - now);
    if (timeout > remaining) {
        reservedCalls_.fetch_sub(1); reservedBytes_.fetch_sub(size);
        promise->set_exception(failure(ErrorCode::InvalidArgument, "timeout overflow")); return future;
    }
    const auto deadline = now + timeout;
    asio::post(strand_, [self = shared_from_this(), address, operation, payload = std::move(payload),
                         promise, size, deadline]() mutable {
        if (self->state_ != State::Running || !self->nextRequest_) {
            self->reservedCalls_.fetch_sub(1); self->reservedBytes_.fetch_sub(size);
            promise->set_exception(failure(ErrorCode::Closed, "Endpoint not connected or IDs exhausted")); return;
        }
        if (deadline <= std::chrono::steady_clock::now()) {
            self->reservedCalls_.fetch_sub(1); self->reservedBytes_.fetch_sub(size);
            promise->set_exception(failure(ErrorCode::Timeout, "deadline expired before send")); return;
        }
        ServiceId bootstrapService = 0;
        if (!self->identity()) {
            try {
                if (address.endpoint != driverEndpoint || address.service != driverService ||
                    operation != static_cast<OperationId>(DriverOperation::Register) || self->initializing_)
                    throw std::invalid_argument("first call must register this session with Driver");
                bootstrapService = ControlCodec::decodeRegistration(payload).service;
            } catch (const std::invalid_argument&) {
                self->reservedCalls_.fetch_sub(1); self->reservedBytes_.fetch_sub(size);
                promise->set_exception(failure(ErrorCode::InvalidArgument, "session not registered")); return;
            }
            self->initializing_ = true;
        }
        const auto id = self->nextRequest_++;
        auto timer = std::make_shared<asio::steady_timer>(self->strand_, deadline);
        self->pending_.emplace(id, Pending{address, operation, promise, timer, size, bootstrapService});
        std::weak_ptr<Endpoint> weak = self;
        timer->async_wait([weak, id](std::error_code ec) {
            if (!ec) if (auto owner = weak.lock()) owner->complete(id, failure(ErrorCode::Timeout, "RPC deadline expired"));
        });
        ProtocolMessage message;
        message.source = self->identity(); message.destination = address.endpoint;
        message.service = address.service; message.operation = operation; message.request = id;
        message.payload = std::move(payload);
        self->connection_->asyncSend(MessageProtocol::encode(message), [weak, id](std::error_code ec) {
            if (ec) if (auto owner = weak.lock()) asio::post(owner->strand_, [owner, id, ec] {
                const auto code = ec == asio::error::no_buffer_space ? ErrorCode::ResourceLimit : ErrorCode::Disconnected;
                owner->complete(id, failure(code, "request write failed", ec));
            });
        });
    });
    return future;
}
Bytes Endpoint::call(ServiceAddress address, OperationId operation, Bytes payload, std::chrono::milliseconds timeout) {
    if (io_.get_executor().running_in_this_thread())
        throw Error(ErrorCode::WouldBlock, "blocking RPC forbidden on Endpoint I/O context");
    return asyncCall(address, operation, std::move(payload), timeout).get();
}
void Endpoint::complete(RequestId id, std::exception_ptr error, Bytes payload) {
    auto found = pending_.find(id);
    if (found == pending_.end()) return;
    auto pending = std::move(found->second);
    pending_.erase(found);
    pending.timer->cancel();
    reservedCalls_.fetch_sub(1); reservedBytes_.fetch_sub(pending.bytes);
    if (pending.bootstrapService) initializing_ = false;
    if (error) pending.promise->set_exception(error);
    else pending.promise->set_value(std::move(payload));
    // Failed/ambiguous bootstrap must not reuse a potentially registered session.
    if (error && pending.bootstrapService && state_ != State::Closed) shutdown(error);
}
void Endpoint::rejectInput() {
    if (inputOverloaded_.exchange(true)) return;
    asio::post(strand_, [self = shared_from_this()] {
        self->shutdown(failure(ErrorCode::ResourceLimit, "RPC input queue overloaded"));
    });
}
void Endpoint::enqueue(Bytes bytes) {
    if (inputOverloaded_.load()) return;
    auto frames = inboundFrames_.load();
    do {
        if (frames >= limits_.maxInboundFrames) { rejectInput(); return; }
    } while (!inboundFrames_.compare_exchange_weak(frames, frames + 1));
    const auto size = bytes.size();
    auto reserved = inboundBytes_.load();
    do {
        if (size > limits_.maxInboundBytes || reserved > limits_.maxInboundBytes - size) {
            inboundFrames_.fetch_sub(1); rejectInput(); return;
        }
    } while (!inboundBytes_.compare_exchange_weak(reserved, reserved + size));
    asio::post(strand_, [self = shared_from_this(), bytes = std::move(bytes), size]() mutable {
        self->inboundFrames_.fetch_sub(1); self->inboundBytes_.fetch_sub(size);
        self->receive(std::move(bytes));
    });
}
void Endpoint::receive(Bytes frame) {
    if (state_ != State::Running) return;
    ProtocolMessage message;
    try { message = MessageProtocol::decode(frame); }
    catch (const std::invalid_argument&) {
        shutdown(failure(ErrorCode::Disconnected, "invalid protocol message from Driver")); return;
    }
    if (message.type == MessageType::Request) {
        if (identity() && message.destination == identity()) request(std::move(message));
        return;
    }
    // Event subscription/Handler integration is a separate phase; it never completes a call.
    if (message.type == MessageType::Event) return;
    auto found = pending_.find(message.request);
    if (found == pending_.end()) return; // Late/unknown response.
    const auto& expected = found->second;
    if ((!expected.bootstrapService && message.destination != identity()) ||
        message.service != expected.expected.service || message.operation != expected.operation ||
        (message.source != expected.expected.endpoint &&
         !(message.type == MessageType::Error && message.source == driverEndpoint))) return;
    if (expected.bootstrapService && message.type == MessageType::Response) {
        try {
            const auto address = ControlCodec::decodeAddress(message.payload);
            if (address.service != expected.bootstrapService || message.destination != address.endpoint)
                throw std::invalid_argument("invalid Driver registration reply");
            identity_.store(address.endpoint);
        } catch (const std::invalid_argument&) {
            shutdown(failure(ErrorCode::Disconnected, "invalid Driver registration reply")); return;
        }
    }
    if (message.type == MessageType::Error)
        complete(message.request, std::make_exception_ptr(Error(ErrorCode::Remote, "remote RPC error",
                                                                message.status, {}, std::move(message.payload))));
    else complete(message.request, {}, std::move(message.payload));
}
void Endpoint::request(ProtocolMessage message) {
    auto found = services_.find(message.service);
    if (found == services_.end()) { respond(std::move(message), {Status::NotFound, {}}); return; }
    const auto context = Context{message.source, message.request};
    auto stub = found->second;
    std::weak_ptr<Endpoint> weak = shared_from_this();
    const auto operation = message.operation;
    // Payload is moved to the service executor; retain only envelope for the response.
    auto payload = std::move(message.payload);
    stub->asyncInvoke(context, operation, std::move(payload), [weak, message = std::move(message)](Reply reply) mutable {
        if (auto self = weak.lock()) asio::post(self->strand_,
            [self, message = std::move(message), reply = std::move(reply)]() mutable {
                self->respond(std::move(message), std::move(reply));
            });
    });
}
void Endpoint::respond(ProtocolMessage request, Reply reply) {
    if (state_ != State::Running) return;
    ProtocolMessage response;
    response.type = reply.status == Status::Ok ? MessageType::Response : MessageType::Error;
    response.source = identity(); response.destination = request.source;
    response.service = request.service; response.operation = request.operation; response.request = request.request;
    response.status = reply.status; response.payload = std::move(reply.payload);
    Bytes frame;
    try { frame = MessageProtocol::encode(response); }
    catch (const std::invalid_argument&) {
        response.type = MessageType::Error; response.status = Status::InternalError; response.payload.clear();
        frame = MessageProtocol::encode(response);
    }
    // If a response cannot be written, close rather than silently lose an accepted request.
    std::weak_ptr<Endpoint> weak = shared_from_this();
    connection_->asyncSend(std::move(frame), [weak](std::error_code ec) {
        if (ec) if (auto owner = weak.lock()) asio::post(owner->strand_, [owner, ec] {
            owner->shutdown(failure(ErrorCode::Disconnected, "response write failed", ec));
        });
    });
}
void Endpoint::shutdown(std::exception_ptr error) {
    if (state_ == State::Closed) return;
    state_ = State::Closed;
    if (connecting_) { connecting_->set_exception(error); connecting_.reset(); }
    while (!pending_.empty()) complete(pending_.begin()->first, error);
    services_.clear();
    if (connection_) connection_->close();
}
void Endpoint::close() {
    asio::post(strand_, [self = shared_from_this()] { self->shutdown(failure(ErrorCode::Closed, "Endpoint closed")); });
}
} // namespace ipc::rpc
