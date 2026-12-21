#pragma once
#include "IServiceB.h"
#include "IServiceBListener.h"
#include "Binder.h"

namespace demo::b {
inline constexpr ipc::ServiceId serviceB = 2;
inline constexpr auto name = "demo.b";
enum class Operation : ipc::OperationId {
    Add = 1,
    Set = 2,
    Subscribe = 3,
    Unsubscribe = 4,
    Count = 5,
    CallPeer = 6
};
inline constexpr ipc::OperationId changed = 1;
class Proxy final : public ipc::rpc::ServiceProxy<IService> {
  public:
    using ServiceProxy::ServiceProxy;
    ipc::rpc::Result<std::uint64_t> registerListener(const std::shared_ptr<IServiceBListener>&);
    ipc::rpc::Result<bool> unregisterListener(std::uint64_t token);
    ipc::rpc::Result<std::int32_t> add(std::int32_t, std::int32_t) override;
    ipc::rpc::Result<std::int32_t> set(std::int32_t) override;
    ipc::rpc::Result<std::uint64_t> subscribe() override;
    ipc::rpc::Result<bool> unsubscribe(std::uint64_t) override;
    ipc::rpc::Result<std::int32_t> subscriberCount() override;
    ipc::rpc::Result<std::int32_t> callPeer(std::int32_t) override;
};

class Stub final : public ipc::rpc::ServiceStub<demo::b::IService> {
  public:
    using ServiceStub::ServiceStub;

  private:
    ipc::rpc::Reply onTransact(ipc::OperationId, const ipc::Bytes&) override;
};

struct Api {
    static constexpr auto id = serviceB;
    static constexpr auto name = demo::b::name;
    static bool sendChanged(ipc::rpc::Binder, ipc::EndpointId, Event);
    using Interface = IService;
    using Proxy = demo::b::Proxy;
    using Stub = demo::b::Stub;
};
} // namespace demo::b
