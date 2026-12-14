#pragma once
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
// Provider contract. Caller identity for subscription is supplied by trusted RPC Context.
class IService {
  public:
    virtual ~IService() = default;
    virtual std::int32_t add(std::int32_t, std::int32_t) = 0;
    virtual std::int32_t set(std::int32_t) = 0;
    virtual std::uint64_t subscribe(ipc::EndpointId) = 0;
    virtual bool unsubscribe(ipc::EndpointId, std::uint64_t) = 0;
    virtual std::int32_t subscriberCount() = 0;
    virtual std::int32_t callPeer(ipc::EndpointId, std::int32_t) = 0;
};
class Proxy {
  public:
    explicit Proxy(ipc::rpc::Remote remote) : proxy_(std::move(remote)) {}
    void onChanged(std::function<void(Event)>) const;
    std::int32_t add(std::int32_t, std::int32_t);
    std::int32_t set(std::int32_t);
    std::uint64_t subscribe();
    bool unsubscribe(std::uint64_t);
    std::int32_t subscriberCount();
    std::int32_t callPeer(std::int32_t);

  private:
    ipc::rpc::Remote proxy_;
};
class Stub final : public ipc::rpc::ServiceStub<demo::b::IService> {
  public:
    using ServiceStub::ServiceStub;
    ipc::rpc::Reply invoke(ipc::OperationId, const ipc::Bytes&, const ipc::rpc::Context&) override;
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
