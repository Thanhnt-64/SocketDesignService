#pragma once
#include "TcpConnection.h"

namespace ipc {
class TcpListener : public std::enable_shared_from_this<TcpListener> {
  public:
    using Ptr = std::shared_ptr<TcpListener>;
    using AcceptHandler = std::function<void(TcpConnection::Ptr)>;
    using ErrorHandler = std::function<void(TcpConnection::Error)>;

    // Opens/binds synchronously (throws on failure); start/stop are thread-safe.
    static Ptr create(asio::io_context&,
                      asio::ip::tcp::endpoint,
                      AcceptHandler,
                      TcpConnection::Callbacks,
                      TransportLimits = {},
                      ErrorHandler = {});
    void start();
    void stop();
    // Immutable after construction, safe to inspect even with I/O running.
    asio::ip::tcp::endpoint localEndpoint() const {
        return endpoint_;
    }

  private:
    TcpListener(asio::io_context&,
                asio::ip::tcp::endpoint,
                AcceptHandler,
                TcpConnection::Callbacks,
                TransportLimits,
                ErrorHandler);
    void acceptNext();
    asio::ip::tcp::acceptor acceptor_;
    asio::strand<asio::any_io_executor> strand_;
    asio::ip::tcp::endpoint endpoint_;
    AcceptHandler accepted_;
    TcpConnection::Callbacks callbacks_;
    TransportLimits limits_;
    ErrorHandler error_;
    bool started_ = false;
    bool stopped_ = false;
};
} // namespace ipc
