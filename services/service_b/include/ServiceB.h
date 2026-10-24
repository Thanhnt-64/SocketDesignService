#pragma once
#include "Service.h"
#include <mutex>
#include <unordered_map>

namespace demo {
class ServiceB final : public IService {
  public:
    explicit ServiceB(ipc::rpc::Endpoint::Ptr endpoint) : endpoint_(std::move(endpoint)) {
    }
    std::int32_t add(std::int32_t, std::int32_t) override;
    std::int32_t set(std::int32_t) override;
    std::uint64_t subscribe(ipc::EndpointId) override;
    bool unsubscribe(ipc::EndpointId, std::uint64_t) override;
    std::int32_t subscriberCount() override;
    std::int32_t callPeer(ipc::EndpointId, std::int32_t) override;
    void peerDisconnected(ipc::EndpointId);

  private:
    ipc::rpc::Endpoint::Ptr endpoint_;
    std::mutex mutex_;
    std::unordered_map<ipc::EndpointId, std::uint64_t> subscribers_;
    std::uint64_t next_ = 1;
};
} // namespace demo
