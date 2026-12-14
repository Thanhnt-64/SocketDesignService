#include "ServiceBListener.h"
#include <stdexcept>

namespace demo::a {
void ServiceBListener::onChanged(b::Event event) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopped_)
        return;
    if (!token_) {
        if (early_.size() >= 64)
            throw std::runtime_error("early event overflow");
        early_.push_back(event);
    } else if (event.subscription == token_) {
        handler_.post(event.value);
    }
}

void ServiceBListener::activate(std::uint64_t token) {
    std::lock_guard<std::mutex> lock(mutex_);
    token_ = token;
    for (auto event : early_)
        if (event.subscription == token_)
            handler_.post(event.value);
    early_.clear();
}

void ServiceBListener::deactivate() {
    // An IPC callback may already hold a strong reference. After this lock
    // is released even that callback can no longer touch the Handler.
    std::lock_guard<std::mutex> lock(mutex_);
    stopped_ = true;
    early_.clear();
}
} // namespace demo::a
