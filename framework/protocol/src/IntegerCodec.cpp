#include "IntegerCodec.h"

namespace ipc {
ipc::Bytes IntegerCodec::integer(std::int32_t value) {
    auto n = static_cast<std::uint32_t>(value);
    return {std::uint8_t(n >> 24), std::uint8_t(n >> 16), std::uint8_t(n >> 8), std::uint8_t(n)};
}
std::int32_t IntegerCodec::integer(const ipc::Bytes& bytes) {
    if (bytes.size() != 4)
        throw std::invalid_argument("integer needs four bytes");
    auto n = (std::uint32_t(bytes[0]) << 24) | (std::uint32_t(bytes[1]) << 16) |
        (std::uint32_t(bytes[2]) << 8) | bytes[3];
    return static_cast<std::int32_t>(n <= 0x7fffffff ? std::int64_t(n)
                                                     : std::int64_t(n) - 0x100000000LL);
}
} // namespace ipc
