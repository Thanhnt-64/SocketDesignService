#pragma once
#include "IntegerCodec.h"
#include "Binder.h"

namespace demo::a {
inline constexpr ipc::ServiceId serviceA = 1;
inline constexpr auto name = "demo.a";
inline constexpr ipc::OperationId pingOperation = 7;

class IService {
  public:
    virtual ~IService() = default;
    virtual std::int32_t ping(std::int32_t value) = 0;
};

class Proxy {
  public:
    explicit Proxy(ipc::rpc::Remote remote) : proxy_(std::move(remote)) {}
    std::int32_t ping(std::int32_t value) const;

  private:
    ipc::rpc::Remote proxy_;
};

class Stub final : public ipc::rpc::ServiceStub<demo::a::IService> {
  public:
    using ServiceStub::ServiceStub;
    ipc::rpc::Reply invoke(ipc::OperationId, const ipc::Bytes&, const ipc::rpc::Context&) override;
};

struct Api {
    static constexpr auto id = serviceA;
    static constexpr auto name = demo::a::name;
    using Interface = IService;
    using Proxy = demo::a::Proxy;
    using Stub = demo::a::Stub;
};
} // namespace demo::a
