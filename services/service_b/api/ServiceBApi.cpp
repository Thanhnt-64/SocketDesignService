#define IPC_LOG_CLASS "Stub"
#include "ServiceBApi.h"
#include "Log.h"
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
void Proxy::onChanged(std::function<void(Event)> callback) const {
    if (!callback) {
        proxy_.listen(changed, {});
        return;
    }
    proxy_.listen(changed, [callback = std::move(callback)](const ipc::Bytes& bytes) {
        callback(Codec::event(bytes));
    });
}
std::int32_t Proxy::add(std::int32_t a, std::int32_t b) {
    auto bytes = Codec::integer(a);
    auto second = Codec::integer(b);
    bytes.insert(bytes.end(), second.begin(), second.end());
    return Codec::integer(
        proxy_.call(static_cast<ipc::OperationId>(Operation::Add), std::move(bytes)));
}
std::int32_t Proxy::set(std::int32_t value) {
    return Codec::integer(
        proxy_.call(static_cast<ipc::OperationId>(Operation::Set), Codec::integer(value)));
}
std::uint64_t Proxy::subscribe() {
    return Codec::token(proxy_.call(static_cast<ipc::OperationId>(Operation::Subscribe), {}));
}
bool Proxy::unsubscribe(std::uint64_t id) {
    return Codec::integer(proxy_.call(static_cast<ipc::OperationId>(Operation::Unsubscribe),
                                      Codec::token(id))) != 0;
}
std::int32_t Proxy::subscriberCount() {
    return Codec::integer(proxy_.call(static_cast<ipc::OperationId>(Operation::Count), {}));
}
std::int32_t Proxy::callPeer(std::int32_t value) {
    return Codec::integer(
        proxy_.call(static_cast<ipc::OperationId>(Operation::CallPeer), Codec::integer(value)));
}
ipc::rpc::Reply Stub::invoke(ipc::OperationId operation,
                             const ipc::Bytes& payload,
                             const ipc::rpc::Context& context) {
    const ipc::log::Trace trace{context.caller,
                                context.request,
                                context.caller,
                                context.callee,
                                context.service,
                                operation};
    IPC_LOG_DEBUG_CTX(trace, "Invoke operation=" << operation);
    switch (static_cast<Operation>(operation)) {
    case Operation::Add:
        if (payload.size() != 8)
            throw std::invalid_argument("add needs two integers");
        return {ipc::Status::Ok,
                Codec::integer(
                    service_->add(Codec::integer(ipc::Bytes(payload.begin(), payload.begin() + 4)),
                                  Codec::integer(ipc::Bytes(payload.begin() + 4, payload.end()))))};
    case Operation::Set:
        return {ipc::Status::Ok, Codec::integer(service_->set(Codec::integer(payload)))};
    case Operation::Subscribe:
        if (!payload.empty())
            throw std::invalid_argument("subscribe takes no arguments");
        return {ipc::Status::Ok, Codec::token(service_->subscribe(context.caller))};
    case Operation::Unsubscribe:
        return {ipc::Status::Ok,
                Codec::integer(service_->unsubscribe(context.caller, Codec::token(payload)))};
    case Operation::Count:
        if (!payload.empty())
            throw std::invalid_argument("count takes no arguments");
        return {ipc::Status::Ok, Codec::integer(service_->subscriberCount())};
    case Operation::CallPeer:
        return {ipc::Status::Ok,
                Codec::integer(service_->callPeer(context.caller, Codec::integer(payload)))};
    default:
        return {ipc::Status::NotFound, {}};
    }
}
} // namespace demo::b
