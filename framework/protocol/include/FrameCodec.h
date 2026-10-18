#pragma once
#include "Bytes.h"
#include <cstddef>
#include <stdexcept>

namespace ipc {
// V1 envelope. Transport inspects framing only; semantic decoding is above it.
struct FrameCodec {
    static constexpr std::uint8_t version = 1;
    static constexpr std::size_t headerSize = 44;
    static constexpr std::size_t maxWireSize = 1024 * 1024;
    static constexpr std::size_t lengthOffset = 4;

    static std::size_t frameSize(const Bytes& header) {
        if (header.size() < headerSize || header[0] != 0xff || header[1] != 0xfe)
            throw std::invalid_argument("invalid frame header");
        if (header[2] != version) throw std::invalid_argument("unsupported protocol version");
        const auto payload = (std::uint32_t(header[4]) << 24) |
                             (std::uint32_t(header[5]) << 16) |
                             (std::uint32_t(header[6]) << 8) | header[7];
        if (payload > maxWireSize - headerSize)
            throw std::invalid_argument("frame exceeds protocol limit");
        return headerSize + payload;
    }
};
} // namespace ipc
