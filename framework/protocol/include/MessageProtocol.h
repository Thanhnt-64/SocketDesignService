#pragma once
#include "FrameCodec.h"
#include "ProtocolMessage.h"

namespace ipc {
// Malformed input throws std::invalid_argument; no partial message is returned.
// decode accepts exactly one frame: caller/transport handles stream boundaries.
struct MessageProtocol {
    static Bytes encode(const ProtocolMessage&);
    static ProtocolMessage decode(const Bytes&);
};
} // namespace ipc
