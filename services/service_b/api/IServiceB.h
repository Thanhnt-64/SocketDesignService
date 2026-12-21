#pragma once
#include "Result.h"
#include <cstdint>

namespace demo::b {
class IService {
  public:
    virtual ~IService() = default;
    virtual ipc::rpc::Result<std::int32_t> add(std::int32_t, std::int32_t) = 0;
    virtual ipc::rpc::Result<std::int32_t> set(std::int32_t) = 0;
    virtual ipc::rpc::Result<std::uint64_t> subscribe() = 0;
    virtual ipc::rpc::Result<bool> unsubscribe(std::uint64_t) = 0;
    virtual ipc::rpc::Result<std::int32_t> subscriberCount() = 0;
    virtual ipc::rpc::Result<std::int32_t> callPeer(std::int32_t) = 0;
};
} // namespace demo::b
