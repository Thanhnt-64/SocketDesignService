#pragma once
#include "ProtocolMessage.h"

namespace ipc::rpc {
struct Context {
    EndpointId caller;
    RequestId request;
    EndpointId callee = 0;
    ServiceId service = 0;
};
struct Reply {
    Status status = Status::Ok;
    Bytes payload;
};

// Generic wire-level dispatch contract. Typed business interfaces stay outside framework.
class IService {
  public:
    virtual ~IService() = default;
    virtual Reply invoke(OperationId, const Bytes&, const Context&) = 0;
};
} // namespace ipc::rpc
