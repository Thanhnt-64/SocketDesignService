#include "TcpConnection.h"
#include "Log.h"
#include <utility>

namespace ipc {
using tcp = asio::ip::tcp;

TcpConnection::TcpConnection(tcp::socket socket,
                             Callbacks callbacks,
                             TransportLimits limits,
                             State state)
    : socket_(std::move(socket)), strand_(asio::make_strand(socket_.get_executor())),
      connectTimer_(strand_), callbacks_(std::move(callbacks)), limits_(limits), state_(state) {
    if (limits_.maxFrameBytes < FrameCodec::headerSize ||
        limits_.maxFrameBytes > FrameCodec::maxWireSize ||
        limits_.maxQueuedBytes < FrameCodec::headerSize || limits_.connectTimeout.count() <= 0)
        throw std::invalid_argument("invalid transport limits");
}

TcpConnection::Ptr
TcpConnection::create(asio::io_context& io, Callbacks cb, TransportLimits limits) {
    return Ptr(new TcpConnection(tcp::socket(io), std::move(cb), limits, State::Idle));
}

TcpConnection::Ptr TcpConnection::adopt(tcp::socket socket, Callbacks cb, TransportLimits limits) {
    if (!socket.is_open())
        throw std::invalid_argument("accepted socket is closed");
    return Ptr(new TcpConnection(std::move(socket), std::move(cb), limits, State::Ready));
}

void TcpConnection::asyncConnect(tcp::endpoint endpoint, Completion done) {
    asio::post(strand_, [self = shared_from_this(), endpoint, done = std::move(done)]() mutable {
        if (self->state_ != State::Idle) {
            if (done)
                done(asio::error::already_started);
            return;
        }
        IPC_LOG_INFO("transport",
                     "TcpConnection",
                     "Connecting address=" << endpoint.address().to_string()
                                           << " port=" << endpoint.port());
        self->state_ = State::Connecting;
        self->connectDone_ = std::move(done);
        self->connectTimer_.expires_after(self->limits_.connectTimeout);
        self->connectTimer_.async_wait(asio::bind_executor(self->strand_, [self](Error ec) {
            if (!ec && self->state_ == State::Connecting)
                self->fail(asio::error::timed_out);
        }));
        self->socket_.async_connect(endpoint, asio::bind_executor(self->strand_, [self](Error ec) {
                                        if (self->state_ != State::Connecting)
                                            return;
                                        if (ec) {
                                            self->fail(ec);
                                            return;
                                        }
                                        self->connectTimer_.cancel();
                                        IPC_LOG_INFO(
                                            "transport", "TcpConnection", "Connection established");
                                        self->state_ = State::Running;
                                        self->finishConnect({});
                                        self->readHeader();
                                    }));
    });
}

void TcpConnection::start() {
    asio::post(strand_, [self = shared_from_this()] {
        if (self->state_ != State::Ready)
            return;
        self->state_ = State::Running;
        self->readHeader();
    });
}

void TcpConnection::readHeader() {
    if (state_ != State::Running)
        return;
    incoming_.resize(FrameCodec::headerSize);
    asio::async_read(
        socket_,
        asio::buffer(incoming_),
        asio::bind_executor(strand_, [self = shared_from_this()](Error ec, std::size_t) {
            if (self->state_ == State::Closed)
                return;
            if (ec) {
                self->fail(ec);
                return;
            }
            std::size_t size;
            try {
                size = FrameCodec::frameSize(self->incoming_);
            } catch (const std::invalid_argument&) {
                self->fail(asio::error::invalid_argument);
                return;
            }
            if (size > self->limits_.maxFrameBytes) {
                self->fail(asio::error::message_size);
                return;
            }
            self->readBody(size);
        }));
}

void TcpConnection::readBody(std::size_t size) {
    incoming_.resize(size);
    asio::async_read(
        socket_,
        asio::buffer(incoming_.data() + FrameCodec::headerSize, size - FrameCodec::headerSize),
        asio::bind_executor(strand_, [self = shared_from_this()](Error ec, std::size_t) {
            if (self->state_ == State::Closed)
                return;
            if (ec) {
                self->fail(ec);
                return;
            }
            IPC_LOG_DEBUG(
                "transport", "TcpConnection", "Frame received bytes=" << self->incoming_.size());
            auto frame = std::move(self->incoming_);
            if (self->callbacks_.onFrame)
                self->callbacks_.onFrame(self, std::move(frame));
            self->readHeader();
        }));
}

void TcpConnection::asyncSend(Bytes frame, Completion done) {
    IPC_LOG_DEBUG("transport", "TcpConnection", "Queue frame bytes=" << frame.size());
    Error rejected;
    try {
        if (FrameCodec::frameSize(frame) != frame.size())
            rejected = asio::error::invalid_argument;
    } catch (const std::invalid_argument&) {
        rejected = asio::error::invalid_argument;
    }
    if (frame.size() > limits_.maxFrameBytes)
        rejected = asio::error::message_size;
    if (rejected) {
        asio::post(strand_, [self = shared_from_this(), done = std::move(done), rejected] {
            if (done)
                done(rejected);
        });
        return;
    }
    const auto size = frame.size();
    auto reserved = reservedBytes_.load();
    do {
        if (size > limits_.maxQueuedBytes || reserved > limits_.maxQueuedBytes - size) {
            asio::post(strand_, [self = shared_from_this(), done = std::move(done)] {
                if (done)
                    done(asio::error::no_buffer_space);
            });
            return;
        }
    } while (!reservedBytes_.compare_exchange_weak(reserved, reserved + size));
    auto item = std::make_shared<Write>(
        Write{std::make_shared<const Bytes>(std::move(frame)), std::move(done)});
    asio::post(strand_, [self = shared_from_this(), item] {
        if (self->state_ != State::Running) {
            self->reservedBytes_.fetch_sub(item->frame->size());
            if (item->done)
                item->done(asio::error::not_connected);
            return;
        }
        self->writes_.push_back(item);
        if (self->writes_.size() == 1)
            self->writeNext();
    });
}

void TcpConnection::writeNext() {
    auto item = writes_.front();
    asio::async_write(
        socket_,
        asio::buffer(*item->frame),
        asio::bind_executor(strand_, [self = shared_from_this(), item](Error ec, std::size_t) {
            // fail() already completed queued writes. item still owns the active buffer.
            if (self->state_ == State::Closed)
                return;
            if (ec) {
                self->fail(ec);
                return;
            }
            self->writes_.pop_front();
            self->reservedBytes_.fetch_sub(item->frame->size());
            if (item->done)
                item->done({});
            if (!self->writes_.empty())
                self->writeNext();
        }));
}

void TcpConnection::finishConnect(Error ec) {
    auto done = std::move(connectDone_);
    if (done)
        done(ec);
}

void TcpConnection::fail(Error ec) {
    if (state_ == State::Closed)
        return;
    IPC_LOG_INFO("transport",
                 "TcpConnection",
                 "Connection closed code=" << ec.value() << " reason=" << ec.message());
    state_ = State::Closed;
    connectTimer_.cancel();
    Error ignored;
    socket_.cancel(ignored);
    socket_.close(ignored);
    finishConnect(ec);
    auto writes = std::exchange(writes_, {});
    for (auto& item : writes) {
        reservedBytes_.fetch_sub(item->frame->size());
        if (item->done)
            item->done(ec);
    }
    if (callbacks_.onClosed)
        callbacks_.onClosed(shared_from_this(), ec);
}

void TcpConnection::close() {
    asio::post(strand_,
               [self = shared_from_this()] { self->fail(asio::error::operation_aborted); });
}
} // namespace ipc
