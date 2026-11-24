#include "TcpListener.h"
#include "Log.h"

namespace ipc {
using tcp = asio::ip::tcp;

TcpListener::TcpListener(asio::io_context& io,
                         tcp::endpoint endpoint,
                         AcceptHandler accepted,
                         TcpConnection::Callbacks callbacks,
                         TransportLimits limits,
                         ErrorHandler error)
    : acceptor_(io), strand_(asio::make_strand(io)), accepted_(std::move(accepted)),
      callbacks_(std::move(callbacks)), limits_(limits), error_(std::move(error)) {
    if (!accepted_ || limits.maxFrameBytes < FrameCodec::headerSize ||
        limits.maxFrameBytes > FrameCodec::maxWireSize ||
        limits.maxQueuedBytes < FrameCodec::headerSize || limits.connectTimeout.count() <= 0)
        throw std::invalid_argument("invalid listener configuration");
    acceptor_.open(endpoint.protocol());
    acceptor_.set_option(tcp::acceptor::reuse_address(true));
    acceptor_.bind(endpoint);
    acceptor_.listen();
    endpoint_ = acceptor_.local_endpoint();
}

TcpListener::Ptr TcpListener::create(asio::io_context& io,
                                     tcp::endpoint endpoint,
                                     AcceptHandler accepted,
                                     TcpConnection::Callbacks callbacks,
                                     TransportLimits limits,
                                     ErrorHandler error) {
    return Ptr(new TcpListener(
        io, endpoint, std::move(accepted), std::move(callbacks), limits, std::move(error)));
}

void TcpListener::start() {
    asio::post(strand_, [self = shared_from_this()] {
        if (self->started_ || self->stopped_)
            return;
        IPC_LOG_INFO("transport", "TcpListener", "Listening port=" << self->endpoint_.port());
        self->started_ = true;
        self->acceptNext();
    });
}

void TcpListener::acceptNext() {
    acceptor_.async_accept(asio::bind_executor(
        strand_, [self = shared_from_this()](TcpConnection::Error ec, tcp::socket socket) {
            if (self->stopped_)
                return;
            if (ec) {
                // Stop on error rather than spin on persistent resource exhaustion.
                IPC_LOG_WARN("transport", "TcpListener", "Accept failed: " << ec.message());
                self->stopped_ = true;
                TcpConnection::Error ignored;
                self->acceptor_.close(ignored);
                if (self->error_)
                    self->error_(ec);
                return;
            }
            auto connection =
                TcpConnection::adopt(std::move(socket), self->callbacks_, self->limits_);
            self->accepted_(connection); // Owner installs lifecycle policy and calls start().
            self->acceptNext();
        }));
}

void TcpListener::stop() {
    asio::post(strand_, [self = shared_from_this()] {
        if (self->stopped_)
            return;
        self->stopped_ = true;
        TcpConnection::Error ignored;
        IPC_LOG_INFO("transport", "TcpListener", "Listener stopped");
        self->acceptor_.cancel(ignored);
        self->acceptor_.close(ignored);
    });
}
} // namespace ipc
