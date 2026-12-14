#include "ServiceAApi.h"

namespace demo::a {
std::int32_t Proxy::ping(std::int32_t value) const {
    return ipc::IntegerCodec::integer(
        proxy_.call(pingOperation, ipc::IntegerCodec::integer(value)));
}
ipc::rpc::Reply Stub::invoke(ipc::OperationId op, const ipc::Bytes& data,
                             const ipc::rpc::Context&) {
    if (op != pingOperation)
        return {ipc::Status::NotFound, {}};
    auto value = service_->ping(ipc::IntegerCodec::integer(data));
    return {ipc::Status::Ok, ipc::IntegerCodec::integer(value)};
}
} // namespace demo::a
