#include "Driver.h"
#include "MessageLog.h"

namespace ipc {
Driver::Driver(asio::io_context& io, DriverLimits limits)
    : io_(io), strand_(asio::make_strand(io)), timer_(strand_), limits_(limits) {
    if (!limits.maxSessions || !limits.maxServicesPerSession || !limits.maxRoutes ||
        !limits.maxRoutesPerCaller || limits.maxInboundBytes < FrameCodec::headerSize ||
        !limits.maxInboundFrames || limits.handshakeTimeout.count() <= 0 ||
        limits.routeTimeout.count() <= 0 || limits.handshakeTimeout > std::chrono::hours(24) ||
        limits.routeTimeout > std::chrono::hours(24))
        throw std::invalid_argument("invalid Driver limits");
}
Driver::Ptr
Driver::create(asio::io_context& io, asio::ip::tcp::endpoint address, DriverLimits limits) {
    auto driver = Ptr(new Driver(io, limits));
    std::weak_ptr<Driver> weak = driver;
    driver->listener_ = TcpListener::create(
        io,
        address,
        [weak](auto connection) {
            if (auto d = weak.lock())
                asio::post(d->strand_, [d, connection] { d->accept(connection); });
            else
                connection->close();
        },
        {[weak](auto c, Bytes bytes) {
             if (auto d = weak.lock())
                 d->enqueue(c, std::move(bytes));
         },
         [weak](auto c, auto) {
             if (auto d = weak.lock())
                 asio::post(d->strand_, [d, c] {
                     auto found = d->identities_.find(c.get());
                     if (found != d->identities_.end())
                         d->drop(found->second);
                 });
         }});
    return driver;
}
Driver::~Driver() {
    timer_.cancel();
    if (listener_)
        listener_->stop();
    for (auto& item : sessions_)
        item.second.connection->close();
}
void Driver::start() {
    asio::post(strand_, [self = shared_from_this()] {
        if (self->started_ || self->stopping_)
            return;
        self->started_ = true;
        IPC_LOG_INFO("driver", "Driver", "Router started port=" << self->localEndpoint().port());
        self->listener_->start();
        self->sweep();
    });
}
std::future<void> Driver::stop() {
    auto done = std::make_shared<std::promise<void>>();
    auto future = done->get_future();
    asio::post(strand_, [self = shared_from_this(), done] {
        IPC_LOG_INFO("driver", "Driver", "Stopping router sessions=" << self->sessions_.size());
        self->stopping_ = true;
        self->listener_->stop();
        self->timer_.cancel();
        while (!self->sessions_.empty())
            self->drop(self->sessions_.begin()->first);
        self->routes_.clear();
        done->set_value();
    });
    return future;
}
void Driver::accept(TcpConnection::Ptr c) {
    if (stopping_ || sessions_.size() >= limits_.maxSessions || !next_) {
        c->close();
        return;
    }
    const auto id = next_++;
    IPC_LOG_INFO("driver", "Driver", "Session accepted endpoint=" << id);
    auto timer = std::make_shared<asio::steady_timer>(strand_, limits_.handshakeTimeout);
    sessions_.emplace(id, Session{c, timer, false, {}});
    identities_[c.get()] = id;
    std::weak_ptr<Driver> weak = shared_from_this();
    timer->async_wait([weak, id](auto ec) {
        if (!ec)
            if (auto d = weak.lock())
                d->drop(id);
    });
    c->start();
}
void Driver::enqueue(TcpConnection::Ptr c, Bytes bytes) {
    auto count = inputFrames_.fetch_add(1);
    if (count >= limits_.maxInboundFrames) {
        inputFrames_.fetch_sub(1);
        c->close();
        return;
    }
    const auto size = bytes.size();
    auto reserved = inputBytes_.load();
    do {
        if (size > limits_.maxInboundBytes || reserved > limits_.maxInboundBytes - size) {
            inputFrames_.fetch_sub(1);
            c->close();
            return;
        }
    } while (!inputBytes_.compare_exchange_weak(reserved, reserved + size));
    asio::post(strand_, [self = shared_from_this(), c, bytes = std::move(bytes), size]() mutable {
        self->inputFrames_.fetch_sub(1);
        self->inputBytes_.fetch_sub(size);
        self->receive(c, std::move(bytes));
    });
}
void Driver::receive(TcpConnection::Ptr c, Bytes bytes) {
    auto who = identities_.find(c.get());
    if (stopping_ || who == identities_.end())
        return;
    const auto source = who->second;
    ProtocolMessage m;
    try {
        m = MessageProtocol::decode(bytes);
    } catch (const std::invalid_argument&) {
        drop(source);
        return;
    }
    m.source = source; // Source always comes from the accepted socket, never client input.
    IPC_LOG_DEBUG_CTX(
        "driver", "Driver", logTrace(m), "Received type=" << static_cast<int>(m.type));
    auto& session = sessions_.at(source);
    if (!session.registered &&
        !(m.type == MessageType::Request && !m.destination && !m.service &&
          m.operation == static_cast<OperationId>(DriverOperation::Register))) {
        drop(source);
        return;
    }
    if (!m.destination) {
        if (m.type == MessageType::Request && !m.service)
            control(source, std::move(m));
        else
            drop(source);
        return;
    }
    if (m.type == MessageType::Response || m.type == MessageType::Error) {
        auto found = routes_.find({m.destination, m.request});
        if (found == routes_.end())
            return; // Late response.
        const auto& request = found->second.envelope;
        if (request.destination != source || request.service != m.service ||
            request.operation != m.operation) {
            drop(source);
            return;
        }
        routes_.erase(found);
        send(m.destination, std::move(m));
        return;
    }
    auto destination = sessions_.find(m.destination);
    if (destination == sessions_.end() || !destination->second.registered) {
        if (m.type == MessageType::Request)
            error(m, Status::NotFound);
        return;
    }
    if (m.type == MessageType::Event) {
        if (!session.services.count(m.service)) {
            drop(source);
            return;
        }
        send(m.destination, std::move(m));
        return;
    }
    if (!destination->second.services.count(m.service)) {
        error(m, Status::NotFound);
        return;
    }
    const Key key{source, m.request};
    if (routes_.count(key)) {
        drop(source);
        return;
    }
    std::size_t owned = 0;
    for (const auto& route : routes_)
        if (route.first.caller == source)
            ++owned;
    if (routes_.size() >= limits_.maxRoutes || owned >= limits_.maxRoutesPerCaller) {
        error(m, Status::Unavailable);
        return;
    }
    auto envelope = m;
    Bytes{}.swap(envelope.payload);
    routes_.emplace(
        key, Route{std::move(envelope), std::chrono::steady_clock::now() + limits_.routeTimeout});
    send(m.destination, std::move(m));
}
void Driver::control(EndpointId source, ProtocolMessage m) {
    try {
        auto& session = sessions_.at(source);
        Bytes reply;
        switch (static_cast<DriverOperation>(m.operation)) {
        case DriverOperation::Register: {
            auto registration = ControlCodec::decodeRegistration(m.payload);
            if (registry_.count(registration.name) ||
                session.services.count(registration.service)) {
                error(m, Status::AlreadyExists);
                return;
            }
            if (session.services.size() >= limits_.maxServicesPerSession) {
                error(m, Status::Unavailable);
                return;
            }
            IPC_LOG_INFO_CTX("registry",
                             "Driver",
                             logTrace(m),
                             "Register name=" << registration.name
                                              << " interface=" << registration.service);
            registry_.emplace(registration.name, ServiceAddress{source, registration.service});
            session.services.emplace(registration.service, std::move(registration.name));
            session.registered = true;
            session.handshake->cancel();
            reply = ControlCodec::encodeAddress({source, registration.service});
            break;
        }
        case DriverOperation::Resolve: {
            auto found = registry_.find(ControlCodec::decodeName(m.payload));
            if (found == registry_.end()) {
                error(m, Status::NotFound);
                return;
            }
            IPC_LOG_DEBUG_CTX("registry",
                              "Driver",
                              logTrace(m),
                              "Resolve provider=" << found->second.endpoint
                                                  << " interface=" << found->second.service);
            reply = ControlCodec::encodeAddress(found->second);
            break;
        }
        case DriverOperation::Unregister: {
            const auto id = ControlCodec::decodeServiceId(m.payload);
            auto found = session.services.find(id);
            if (found == session.services.end()) {
                error(m, Status::PermissionDenied);
                return;
            }
            IPC_LOG_INFO_CTX(
                "registry", "Driver", logTrace(m), "Unregister name=" << found->second);
            registry_.erase(found->second);
            session.services.erase(found);
            std::vector<ProtocolMessage> failed;
            for (auto it = routes_.begin(); it != routes_.end();) {
                if (it->second.envelope.destination == source &&
                    it->second.envelope.service == id) {
                    failed.push_back(it->second.envelope);
                    it = routes_.erase(it);
                } else
                    ++it;
            }
            for (const auto& request : failed)
                error(request, Status::Unavailable);
            break;
        }
        default:
            error(m, Status::NotFound);
            return;
        }
        m.type = MessageType::Response;
        m.destination = source;
        m.source = 0;
        m.payload = std::move(reply);
        send(source, std::move(m));
    } catch (const std::invalid_argument&) {
        error(m, Status::InvalidRequest);
    }
}
void Driver::error(const ProtocolMessage& request, Status status) {
    IPC_LOG_WARN_CTX("driver",
                     "Driver",
                     logTrace(request),
                     "Request rejected status=" << static_cast<int>(status));
    auto reply = request;
    reply.type = MessageType::Error;
    reply.destination = request.source;
    reply.source = 0;
    reply.status = status;
    reply.payload.clear();
    send(reply.destination, std::move(reply));
}
void Driver::send(EndpointId id, ProtocolMessage message) {
    IPC_LOG_DEBUG_CTX("driver",
                      "Driver",
                      logTrace(message),
                      "Forward type=" << static_cast<int>(message.type)
                                      << " bytes=" << message.payload.size());
    auto found = sessions_.find(id);
    if (found == sessions_.end())
        return;
    std::weak_ptr<Driver> weak = shared_from_this();
    found->second.connection->asyncSend(MessageProtocol::encode(message), [weak, id](auto ec) {
        if (ec)
            if (auto d = weak.lock())
                asio::post(d->strand_, [d, id] { d->drop(id); });
    });
}
void Driver::drop(EndpointId id) {
    auto found = sessions_.find(id);
    if (found == sessions_.end())
        return;
    IPC_LOG_INFO("driver",
                 "Driver",
                 "Session closed endpoint=" << id << " services=" << found->second.services.size());
    const bool notify = found->second.registered && !stopping_;
    for (const auto& service : found->second.services)
        registry_.erase(service.second);
    found->second.handshake->cancel();
    found->second.connection->close();
    identities_.erase(found->second.connection.get());
    sessions_.erase(found);
    std::vector<ProtocolMessage> failed;
    for (auto it = routes_.begin(); it != routes_.end();) {
        if (it->first.caller == id)
            it = routes_.erase(it);
        else if (it->second.envelope.destination == id) {
            failed.push_back(it->second.envelope);
            it = routes_.erase(it);
        } else
            ++it;
    }
    if (stopping_)
        return;
    for (const auto& m : failed)
        error(m, Status::Unavailable);
    if (notify)
        for (const auto& session : sessions_)
            if (session.second.registered) {
                ProtocolMessage event;
                event.type = MessageType::Event;
                event.source = 0;
                event.destination = session.first;
                event.operation = static_cast<OperationId>(DriverOperation::PeerDisconnected);
                event.payload = ControlCodec::encodeEndpoint(id);
                send(session.first, std::move(event));
            }
}
void Driver::sweep() {
    timer_.expires_after(std::chrono::milliseconds(100));
    std::weak_ptr<Driver> weak = shared_from_this();
    timer_.async_wait([weak](auto ec) {
        if (!ec)
            if (auto d = weak.lock()) {
                std::vector<ProtocolMessage> expired;
                const auto now = std::chrono::steady_clock::now();
                for (auto it = d->routes_.begin(); it != d->routes_.end();) {
                    if (it->second.deadline <= now) {
                        expired.push_back(it->second.envelope);
                        it = d->routes_.erase(it);
                    } else
                        ++it;
                }
                for (const auto& request : expired)
                    d->error(request, Status::Unavailable);
                if (!d->stopping_)
                    d->sweep();
            }
    });
}
} // namespace ipc
