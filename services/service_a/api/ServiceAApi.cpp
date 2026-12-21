#include "ServiceAApi.h"
#include "IntegerCodec.h"

namespace demo::a {
ipc::rpc::Result<std::int32_t> Proxy::ping(std::int32_t value) {
    return ipc::rpc::asResult([&] {
        return ipc::IntegerCodec::integer(transact(pingOperation, ipc::IntegerCodec::integer(value)));
    });
}
ipc::rpc::Reply Stub::onTransact(ipc::OperationId op, const ipc::Bytes& data) {
    if (op != pingOperation)
        return {ipc::Status::NotFound, {}};
    return ipc::rpc::encodeReply(service_->ping(ipc::IntegerCodec::integer(data)),
                                 [](auto value) { return ipc::IntegerCodec::integer(value); });
}
} // namespace demo::a
