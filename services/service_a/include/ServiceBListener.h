#pragma once
#include "IServiceBListener.h"
#include "ValueHandler.h"

namespace demo::a {
class ServiceBListener final : public b::IServiceBListener {
  public:
    explicit ServiceBListener(ValueHandler& handler) : handler_(handler) {}
    void onChanged(b::Event event) override;
    void activate(std::uint64_t token);
    void deactivate();

  private:
    ValueHandler& handler_;
    std::mutex mutex_;
    std::deque<b::Event> early_;
    std::uint64_t token_ = 0;
    bool stopped_ = false;
};
} // namespace demo::a
