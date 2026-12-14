#pragma once
#include <cstdint>

namespace demo::a {
class IService {
  public:
    virtual ~IService() = default;
    virtual std::int32_t ping(std::int32_t value) = 0;
};
} // namespace demo::a
