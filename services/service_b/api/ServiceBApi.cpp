#include "ServiceBApi.h"
#include "IntegerCodec.h"
namespace demo::b {
namespace {
struct Codec : ipc::IntegerCodec {
    static ipc::Bytes token(std::uint64_t);
    static std::uint64_t token(const ipc::Bytes&);
    static ipc::Bytes event(Event);
    static Event event(const ipc::Bytes&);
};

ipc::Bytes Codec::token(std::uint64_t n) {
    return ipc::ControlCodec::encodeEndpoint(n);
}
std::uint64_t Codec::token(const ipc::Bytes& bytes) {
    return ipc::ControlCodec::decodeEndpoint(bytes);
}
ipc::Bytes Codec::event(Event event) {
    auto bytes = token(event.subscription);
    auto value = integer(event.value);
    bytes.insert(bytes.end(), value.begin(), value.end());
    return bytes;
}
Event Codec::event(const ipc::Bytes& bytes) {
    if (bytes.size() != 12)
        throw std::invalid_argument("invalid changed event");
    return {token(ipc::Bytes(bytes.begin(), bytes.begin() + 8)),
            integer(ipc::Bytes(bytes.begin() + 8, bytes.end()))};
}
} // namespace

bool Api::sendChanged(ipc::rpc::Binder binder, ipc::EndpointId peer, Event event) {
    return binder.notify<Api>(peer, changed, Codec::event(event));
}
ipc::rpc::Result<std::uint64_t>
Proxy::registerListener(const std::shared_ptr<IServiceBListener>& listener) {
    if (!listener)
        return ipc::rpc::Failure{ipc::rpc::ErrorCode::InvalidArgument, "null listener",
                                 ipc::Status::InvalidRequest, {}, {}};
    // Install the local route first: an event can precede the subscribe reply.
    listen(changed, [weak = std::weak_ptr<IServiceBListener>(listener)](const ipc::Bytes& bytes) {
        if (auto target = weak.lock())
            target->onChanged(Codec::event(bytes));
    });
    auto token = subscribe();
    if (!token.ok())
        listen(changed, {});
    return token;
}
ipc::rpc::Result<bool> Proxy::unregisterListener(std::uint64_t token) {
    listen(changed, {});
    return unsubscribe(token);
}
ipc::rpc::Result<std::int32_t> Proxy::add(std::int32_t a, std::int32_t b) {
    auto bytes = Codec::integer(a);
    auto second = Codec::integer(b);
    bytes.insert(bytes.end(), second.begin(), second.end());
    return ipc::rpc::asResult([&] {
        return Codec::integer(transact(Operation::Add, std::move(bytes)));
    });
}
ipc::rpc::Result<std::int32_t> Proxy::set(std::int32_t value) {
    return ipc::rpc::asResult([&] {
        return Codec::integer(transact(Operation::Set, Codec::integer(value)));
    });
}
ipc::rpc::Result<std::uint64_t> Proxy::subscribe() {
    return ipc::rpc::asResult([&] {
        return Codec::token(transact(Operation::Subscribe));
    });
}
ipc::rpc::Result<bool> Proxy::unsubscribe(std::uint64_t id) {
    return ipc::rpc::asResult([&] {
        return Codec::integer(transact(Operation::Unsubscribe, Codec::token(id))) != 0;
    });
}
ipc::rpc::Result<std::int32_t> Proxy::subscriberCount() {
    return ipc::rpc::asResult([&] {
        return Codec::integer(transact(Operation::Count));
    });
}
ipc::rpc::Result<std::int32_t> Proxy::callPeer(std::int32_t value) {
    return ipc::rpc::asResult([&] {
        return Codec::integer(transact(Operation::CallPeer, Codec::integer(value)));
    });
}
ipc::rpc::Reply Stub::onTransact(ipc::OperationId operation, const ipc::Bytes& payload) {
    const auto integer = [](auto value) { return Codec::integer(value); };
    switch (static_cast<Operation>(operation)) {
    case Operation::Add: {
        if (payload.size() != 8)
            throw std::invalid_argument("add needs two integers");
        auto a = Codec::integer(ipc::Bytes(payload.begin(), payload.begin() + 4));
        auto b = Codec::integer(ipc::Bytes(payload.begin() + 4, payload.end()));
        return ipc::rpc::encodeReply(service_->add(a, b), integer);
    }
    case Operation::Set:
        return ipc::rpc::encodeReply(service_->set(Codec::integer(payload)), integer);
    case Operation::Subscribe:
        if (!payload.empty())
            throw std::invalid_argument("subscribe takes no arguments");
        return ipc::rpc::encodeReply(service_->subscribe(), [](auto id) { return Codec::token(id); });
    case Operation::Unsubscribe:
        return ipc::rpc::encodeReply(service_->unsubscribe(Codec::token(payload)), integer);
    case Operation::Count:
        if (!payload.empty())
            throw std::invalid_argument("count takes no arguments");
        return ipc::rpc::encodeReply(service_->subscriberCount(), integer);
    case Operation::CallPeer:
        return ipc::rpc::encodeReply(service_->callPeer(Codec::integer(payload)), integer);
    default:
        return {ipc::Status::NotFound, {}};
    }
}
} // namespace demo::b
