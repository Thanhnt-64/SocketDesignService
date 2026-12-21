#pragma once
#include "IServiceA.h"
#include "Binder.h"

namespace demo::a {
inline constexpr ipc::ServiceId serviceA = 1;
inline constexpr auto name = "demo.a";
inline constexpr ipc::OperationId pingOperation = 7;

class Proxy final : public ipc::rpc::ServiceProxy<IService> {
  public:
    using ServiceProxy::ServiceProxy;
    ipc::rpc::Result<std::int32_t> ping(std::int32_t value) override;
};

class Stub final : public ipc::rpc::ServiceStub<demo::a::IService> {
  public:
    using ServiceStub::ServiceStub;

  private:
    ipc::rpc::Reply onTransact(ipc::OperationId, const ipc::Bytes&) override;
};

struct Api {
    static constexpr auto id = serviceA;
    static constexpr auto name = demo::a::name;
    using Interface = IService;
    using Proxy = demo::a::Proxy;
    using Stub = demo::a::Stub;
};
} // namespace demo::a
