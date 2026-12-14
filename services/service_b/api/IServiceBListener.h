#pragma once
#include <cstdint>

namespace demo::b {
struct Event {
    std::uint64_t subscription;
    std::int32_t value;
};

// A local callback in the subscribing process. Only Event data crosses IPC.
class IServiceBListener {
  public:
    virtual ~IServiceBListener() = default;
    virtual void onChanged(Event event) = 0;
};
} // namespace demo::b
