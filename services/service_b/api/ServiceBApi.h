#pragma once
#include "IServiceB.h"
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
struct Event {
    std::uint64_t subscription;
    std::int32_t value;
};
class Proxy final : public ipc::rpc::ServiceProxy<IService> {
  public:
    using ServiceProxy::ServiceProxy;
    void onChanged(std::function<void(Event)>) const;
    std::int32_t add(std::int32_t, std::int32_t) override;
    std::int32_t set(std::int32_t) override;
    std::uint64_t subscribe() override;
    bool unsubscribe(std::uint64_t) override;
    std::int32_t subscriberCount() override;
    std::int32_t callPeer(std::int32_t) override;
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
