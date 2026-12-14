#pragma once
#include "Handler.h"
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>

namespace demo::a {
// Each component has its own inbox. ServiceA chooses the dispatch thread.
class ValueHandler final : public Handler {
  public:
    using Handler::Handler;
    void post(std::int32_t value);
    bool waitFor(std::int32_t value);

  private:
    void handleMessage(const Message&) override;
    std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<std::int32_t> pending_;
    std::optional<std::int32_t> last_;
};
} // namespace demo::a
