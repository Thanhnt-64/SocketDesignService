#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace ipc {
using Bytes = std::vector<std::uint8_t>;

// Framing of the existing MessageProtocol::toBytes() format, not a new wire format.
// magic[2], destination[16], source[16], totalLength[2], service[4], type[1], method[1].
// Semantic decoding and the future protocol versioning belong above transport.
struct FrameCodec {
    static constexpr std::size_t headerSize = 42;
    static constexpr std::size_t maxWireSize = 65535;

    static std::size_t frameSize(const Bytes& header) {
        if (header.size() < headerSize || header[0] != 0xff || header[1] != 0xfe)
            throw std::invalid_argument("invalid frame header");
        const auto size = (std::size_t(header[34]) << 8) | header[35];
        if (size < headerSize) throw std::invalid_argument("invalid frame length");
        return size;
    }
};
} // namespace ipc
