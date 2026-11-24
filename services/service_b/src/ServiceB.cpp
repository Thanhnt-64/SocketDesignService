#include "ServiceB.h"
#include "Log.h"
#include <limits>
namespace demo {
std::int32_t ServiceB::add(std::int32_t a, std::int32_t b) {
    IPC_LOG_DEBUG("service", "ServiceB", "API add a=" << a << " b=" << b);
    const auto sum = std::int64_t(a) + b;
    if (sum < std::numeric_limits<std::int32_t>::min() ||
        sum > std::numeric_limits<std::int32_t>::max())
        throw std::invalid_argument("addition overflow");
    return static_cast<std::int32_t>(sum);
}
std::int32_t ServiceB::set(std::int32_t value) {
    IPC_LOG_INFO("service", "ServiceB", "Publish changed value=" << value);
    std::unordered_map<ipc::EndpointId, std::uint64_t> peers;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        peers = subscribers_;
    }
    for (const auto& peer : peers) {
        auto result =
            endpoint_
                ->notify({peer.first, serviceB}, changed, Codec::event(Event{peer.second, value}))
                .get();
        if (!result.ok())
            peerDisconnected(peer.first);
    }
    return value;
}
std::uint64_t ServiceB::subscribe(ipc::EndpointId peer) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto found = subscribers_.find(peer);
    if (found != subscribers_.end())
        return found->second;
    if (subscribers_.size() >= 128 || !next_)
        throw std::runtime_error("subscription limit");
    const auto id = next_++;
    IPC_LOG_INFO("subscription", "ServiceB", "Subscribe peer=" << peer << " token=" << id);
    subscribers_.emplace(peer, id);
    return id;
}
bool ServiceB::unsubscribe(ipc::EndpointId peer, std::uint64_t id) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto found = subscribers_.find(peer);
    if (found == subscribers_.end() || found->second != id)
        return false;
    IPC_LOG_INFO("subscription", "ServiceB", "Unsubscribe peer=" << peer << " token=" << id);
    subscribers_.erase(found);
    return true;
}
std::int32_t ServiceB::subscriberCount() {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<std::int32_t>(subscribers_.size());
}
void ServiceB::peerDisconnected(ipc::EndpointId peer) {
    std::lock_guard<std::mutex> lock(mutex_);
    IPC_LOG_INFO("subscription", "ServiceB", "Cleanup disconnected peer=" << peer);
    subscribers_.erase(peer);
}
std::int32_t ServiceB::callPeer(ipc::EndpointId peer, std::int32_t value) {
    ipc::rpc::Proxy proxy(endpoint_, {peer, serviceA});
    return Codec::integer(
        proxy.call(static_cast<ipc::OperationId>(Operation::Ping), Codec::integer(value)));
}
} // namespace demo
