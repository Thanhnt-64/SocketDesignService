#pragma once
#include "Bytes.h"
#include <stdexcept>

namespace ipc {
struct IntegerCodec {
    static Bytes integer(std::int32_t);
    static std::int32_t integer(const Bytes&);
};
} // namespace ipc
