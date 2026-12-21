#pragma once
#include "IServiceB.h"
#include "Binder.h"
#include <mutex>
#include <unordered_map>

namespace demo::b {
class ServiceB final : public IService {
  public:
    static std::shared_ptr<ServiceB> create(ipc::rpc::Binder);
    ipc::rpc::Result<std::int32_t> add(std::int32_t, std::int32_t) override;
    ipc::rpc::Result<std::int32_t> set(std::int32_t) override;
    ipc::rpc::Result<std::uint64_t> subscribe() override;
    ipc::rpc::Result<bool> unsubscribe(std::uint64_t) override;
    ipc::rpc::Result<std::int32_t> subscriberCount() override;
    ipc::rpc::Result<std::int32_t> callPeer(std::int32_t) override;
    void peerDisconnected(ipc::EndpointId);

  private:
    explicit ServiceB(ipc::rpc::Binder binder) : binder_(binder) {}
    ipc::rpc::Binder binder_;
    std::mutex mutex_;
    std::unordered_map<ipc::EndpointId, std::uint64_t> subscribers_;
    std::uint64_t next_ = 1;
};
} // namespace demo::b
