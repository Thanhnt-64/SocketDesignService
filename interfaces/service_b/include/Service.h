#pragma once
#include "Proxy.h"

namespace demo {
inline constexpr ipc::ServiceId serviceA = 1, serviceB = 2;
enum class Operation : ipc::OperationId {
    Add = 1,
    Set = 2,
    Subscribe = 3,
    Unsubscribe = 4,
    Count = 5,
    CallPeer = 6,
    Ping = 7
};
inline constexpr ipc::OperationId changed = 1;
struct Event {
    std::uint64_t subscription;
    std::int32_t value;
};
struct Codec {
    static ipc::Bytes integer(std::int32_t);
    static std::int32_t integer(const ipc::Bytes&);
    static ipc::Bytes token(std::uint64_t);
    static std::uint64_t token(const ipc::Bytes&);
    static ipc::Bytes event(Event);
    static Event event(const ipc::Bytes&);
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
    Proxy(ipc::rpc::Endpoint::Ptr endpoint, ipc::ServiceAddress address)
        : proxy_(std::move(endpoint), address) {
    }
    std::int32_t add(std::int32_t, std::int32_t);
    std::int32_t set(std::int32_t);
    std::uint64_t subscribe();
    bool unsubscribe(std::uint64_t);
    std::int32_t subscriberCount();
    std::int32_t callPeer(std::int32_t);

  private:
    ipc::rpc::Proxy proxy_;
};
class Stub final : public ipc::rpc::IService {
  public:
    explicit Stub(std::shared_ptr<demo::IService> service) : service_(std::move(service)) {
        if (!service_)
            throw std::invalid_argument("null service");
    }
    ipc::rpc::Reply invoke(ipc::OperationId, const ipc::Bytes&, const ipc::rpc::Context&) override;

  private:
    std::shared_ptr<demo::IService> service_;
};
} // namespace demo
