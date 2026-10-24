#pragma once

#include "FrameCodec.h"
#include <asio.hpp>
#include <system_error>
#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <memory>

namespace ipc {
struct TransportLimits {
    std::size_t maxFrameBytes = FrameCodec::maxWireSize;
    std::size_t maxQueuedBytes = 1024 * 1024;
    std::chrono::milliseconds connectTimeout{5000};
};

class TcpConnection : public std::enable_shared_from_this<TcpConnection> {
  public:
    using Ptr = std::shared_ptr<TcpConnection>;
    using Error = std::error_code;
    using Completion = std::function<void(Error)>;
    struct Callbacks {
        std::function<void(Ptr, Bytes)> onFrame;
        std::function<void(Ptr, Error)> onClosed;
    };

    static Ptr create(asio::io_context&, Callbacks, TransportLimits = {});
    static Ptr adopt(asio::ip::tcp::socket, Callbacks, TransportLimits = {});

    // Thread-safe entry points. Callbacks run on this connection's strand, must
    // not block or throw. The caller owns/runs io_context until shutdown drains.
    void asyncConnect(asio::ip::tcp::endpoint, Completion);
    void start(); // For an accepted socket; connect starts reads automatically.
    void asyncSend(Bytes frame, Completion = {});
    void close(); // Idempotent; onClosed fires once, including local close.

  private:
    enum class State { Idle, Connecting, Ready, Running, Closed };
    struct Write {
        std::shared_ptr<const Bytes> frame;
        Completion done;
    };
    TcpConnection(asio::ip::tcp::socket, Callbacks, TransportLimits, State);
    void readHeader();
    void readBody(std::size_t);
    void writeNext();
    void fail(Error);
    void finishConnect(Error);

    asio::ip::tcp::socket socket_;
    asio::strand<asio::any_io_executor> strand_;
    asio::steady_timer connectTimer_;
    Callbacks callbacks_;
    const TransportLimits limits_;
    State state_;
    Completion connectDone_;
    Bytes incoming_;
    std::deque<std::shared_ptr<Write>> writes_;
    // Includes sends posted to the strand but not yet admitted to writes_.
    std::atomic<std::size_t> reservedBytes_{0};
};
} // namespace ipc
