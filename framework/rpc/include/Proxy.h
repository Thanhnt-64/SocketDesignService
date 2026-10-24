#pragma once
#include "Endpoint.h"

namespace ipc::rpc {
// Generic remote-service handle. Typed Bp adapters compose this class.
class Proxy {
  public:
    Proxy(std::shared_ptr<Endpoint> endpoint, ServiceAddress address)
        : endpoint_(std::move(endpoint)), address_(address) {
        if (!endpoint_)
            throw std::invalid_argument("null Endpoint");
    }
    Bytes call(OperationId operation,
               Bytes payload,
               std::chrono::milliseconds timeout = std::chrono::seconds(5)) const {
        return endpoint_->call(address_, operation, std::move(payload), timeout);
    }
    std::future<Result<Bytes>>
    asyncCall(OperationId operation,
              Bytes payload,
              std::chrono::milliseconds timeout = std::chrono::seconds(5)) const {
        return endpoint_->asyncCall(address_, operation, std::move(payload), timeout);
    }

  private:
    std::shared_ptr<Endpoint> endpoint_;
    ServiceAddress address_;
};
} // namespace ipc::rpc
