#define IPC_LOG_CLASS "ServiceB"
#include "ServiceB.h"
#include "ServiceBApi.h"
#include "ServiceAApi.h"
#include "Log.h"
#include <limits>
namespace demo::b {
std::shared_ptr<ServiceB> ServiceB::create(ipc::rpc::Binder binder) {
    auto service = std::shared_ptr<ServiceB>(new ServiceB(binder));
    binder.onDisconnect([weak = std::weak_ptr<ServiceB>(service)](ipc::EndpointId peer) {
        if (auto owner = weak.lock())
            owner->peerDisconnected(peer);
    });
    return service;
}
ipc::rpc::Result<std::int32_t> ServiceB::add(std::int32_t a, std::int32_t b) {
    IPC_LOG_DEBUG("API add a=" << a << " b=" << b);
    const auto sum = std::int64_t(a) + b;
    if (sum < std::numeric_limits<std::int32_t>::min() ||
        sum > std::numeric_limits<std::int32_t>::max())
        return ipc::rpc::Failure{ipc::rpc::ErrorCode::InvalidArgument, "addition overflow",
                                 ipc::Status::InvalidRequest, {}, {}};
    return static_cast<std::int32_t>(sum);
}
ipc::rpc::Result<std::int32_t> ServiceB::set(std::int32_t value) {
    IPC_LOG_INFO("Publish changed value=" << value);
    std::unordered_map<ipc::EndpointId, std::uint64_t> peers;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        peers = subscribers_;
    }
    for (const auto& peer : peers) {
        if (!Api::sendChanged(binder_, peer.first, {peer.second, value}))
            peerDisconnected(peer.first);
    }
    return value;
}
ipc::rpc::Result<std::uint64_t> ServiceB::subscribe() {
    const auto peer = ipc::rpc::Binder::callingPeer();
    std::lock_guard<std::mutex> lock(mutex_);
    auto found = subscribers_.find(peer);
    if (found != subscribers_.end())
        return found->second;
    if (subscribers_.size() >= 128 || !next_)
        return ipc::rpc::Failure{ipc::rpc::ErrorCode::ResourceLimit, "subscription limit",
                                 ipc::Status::Unavailable, {}, {}};
    const auto id = next_++;
    IPC_LOG_INFO("Subscribe peer=" << peer << " token=" << id);
    subscribers_.emplace(peer, id);
    return id;
}
ipc::rpc::Result<bool> ServiceB::unsubscribe(std::uint64_t id) {
    const auto peer = ipc::rpc::Binder::callingPeer();
    std::lock_guard<std::mutex> lock(mutex_);
    auto found = subscribers_.find(peer);
    if (found == subscribers_.end() || found->second != id)
        return false;
    IPC_LOG_INFO("Unsubscribe peer=" << peer << " token=" << id);
    subscribers_.erase(found);
    return true;
}
ipc::rpc::Result<std::int32_t> ServiceB::subscriberCount() {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<std::int32_t>(subscribers_.size());
}
void ServiceB::peerDisconnected(ipc::EndpointId peer) {
    std::lock_guard<std::mutex> lock(mutex_);
    IPC_LOG_INFO("Cleanup disconnected peer=" << peer);
    subscribers_.erase(peer);
}
ipc::rpc::Result<std::int32_t> ServiceB::callPeer(std::int32_t value) {
    const auto peer = ipc::rpc::Binder::callingPeer();
    return binder_.getPeer<a::Api>(peer).ping(value);
}
} // namespace demo::b
