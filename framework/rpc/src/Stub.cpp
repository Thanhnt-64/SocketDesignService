#include "Stub.h"
#include "Log.h"
#include <stdexcept>

namespace ipc::rpc {
Stub::Stub(std::shared_ptr<IService> service, asio::any_io_executor executor, std::size_t capacity)
    : service_(std::move(service)), executor_(asio::make_strand(executor)), capacity_(capacity) {
    if (!service_ || !capacity_)
        throw std::invalid_argument("invalid Stub configuration");
}
void Stub::asyncInvoke(Context context, OperationId operation, Bytes bytes, Completion done) {
    if (!done)
        throw std::invalid_argument("Stub completion is required");
    auto queued = queued_.load();
    do {
        if (queued >= capacity_) {
            IPC_LOG_WARN("rpc", "Stub", "Service executor queue full capacity=" << capacity_);
            done({Status::Unavailable, {}});
            return;
        }
    } while (!queued_.compare_exchange_weak(queued, queued + 1));
    asio::post(executor_,
               [self = shared_from_this(),
                context,
                operation,
                bytes = std::move(bytes),
                done = std::move(done)]() mutable {
                   const ipc::log::Trace trace{context.caller,
                                               context.request,
                                               context.caller,
                                               context.callee,
                                               context.service,
                                               operation};
                   IPC_LOG_DEBUG_CTX("rpc", "Stub", trace, "Invoke operation=" << operation);
                   Reply reply;
                   try {
                       reply = self->service_->invoke(operation, bytes, context);
                   } catch (const std::invalid_argument&) {
                       IPC_LOG_WARN(
                           "rpc", "Stub", "Invalid business request operation=" << operation);
                       reply = {Status::InvalidRequest, {}};
                   } catch (...) {
                       IPC_LOG_ERROR(
                           "rpc", "Stub", "Service implementation threw operation=" << operation);
                       reply = {Status::InternalError, {}};
                   }
                   self->queued_.fetch_sub(1);
                   done(std::move(reply));
               });
}
} // namespace ipc::rpc
