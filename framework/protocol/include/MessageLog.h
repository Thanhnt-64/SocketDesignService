#pragma once
#include "Log.h"
#include "ProtocolMessage.h"
namespace ipc {
inline log::Trace logTrace(const ProtocolMessage& message) {
    const bool reply = message.type == MessageType::Response || message.type == MessageType::Error;
    return {reply ? message.destination : message.source,
            message.request,
            message.source,
            message.destination,
            message.service,
            message.operation};
}
} // namespace ipc
