#pragma once
#include "ServiceAApi.h"
#include "Binder.h"

namespace demo::a {
class ServiceA final : public IService {
  public:
    static std::shared_ptr<ServiceA> create(ipc::rpc::Binder) {
        return std::make_shared<ServiceA>();
    }
    static void run(ipc::rpc::Binder, const std::string& mode);
    std::int32_t ping(std::int32_t value) override;
};
} // namespace demo::a
