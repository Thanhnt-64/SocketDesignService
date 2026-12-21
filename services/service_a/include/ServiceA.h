#pragma once
#include "Binder.h"
#include "IServiceA.h"
#include "ServiceBListener.h"
#include <thread>

namespace demo::a {
class ServiceA final : public IService {
  public:
    static std::shared_ptr<ServiceA> create(ipc::rpc::Binder binder) {
        return std::make_shared<ServiceA>(binder);
    }
    explicit ServiceA(ipc::rpc::Binder binder);
    ~ServiceA() override;
    void run(const std::string& mode);
    ipc::rpc::Result<std::int32_t> ping(std::int32_t value) override;

  private:
    // Only wakes the owner thread. A synchronous Resolve must not block the Looper.
    class DiscoveryHandler final : public Handler {
      public:
        using Handler::Handler;
        void waitForRetry();

      private:
        void handleMessage(const Message&) override;
        std::mutex mutex_;
        std::condition_variable ready_;
        bool due_ = false;
    };
    ipc::rpc::Binder binder_;
    Looper looper_;
    DiscoveryHandler discovery_{looper_};
    ValueHandler pingHandler_{looper_};
    ValueHandler changeHandler_{looper_};
    std::shared_ptr<ServiceBListener> listener_ =
        std::make_shared<ServiceBListener>(changeHandler_);
    std::thread worker_;
};
} // namespace demo::a
