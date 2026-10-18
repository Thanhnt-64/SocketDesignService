#pragma once
#include <vector>
#include <string>
#include <cstdint>

class SocketBuffer {
public:
    SocketBuffer() = default;
    explicit SocketBuffer(const std::vector<uint8_t>& data) : buffer_(data) {}
    explicit SocketBuffer(const std::string& str) {
        buffer_.assign(str.begin(), str.end());
    }

    /* access data*/
    const std::vector<uint8_t>& data() const {
        return buffer_;
    }
    std::vector<uint8_t>& data() {
        return buffer_;
    }

    /* Support to conver to string (if need)*/
    std::string toString() const {
        return std::string(buffer_.begin(), buffer_.end());
    }

    void append(const std::vector<uint8_t>& more) {
        buffer_.insert(buffer_.end(), more.begin(), more.end());
    }

    std::size_t size() const { return buffer_.size(); }
    bool empty() const { return buffer_.empty(); }

    uint8_t& operator[](std::size_t index) { return buffer_[index]; }
    const uint8_t& operator[](std::size_t index) const { return buffer_[index]; }

    auto begin() { return buffer_.begin(); }
    auto end() { return buffer_.end(); }
    auto begin() const { return buffer_.begin(); }
    auto end() const { return buffer_.end(); }

    /* Clear buffer*/
    void clear() {buffer_.clear();}
private:
    std::vector<uint8_t> buffer_;
};