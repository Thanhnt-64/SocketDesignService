#pragma once
#include "Result.h"
#include <cstdint>

namespace demo::a {
class IService {
  public:
    virtual ~IService() = default;
    virtual ipc::rpc::Result<std::int32_t> ping(std::int32_t value) = 0;
};
} // namespace demo::a
