#include "SSocket.h"
#include <iostream>

SSocket::SSocket(boost::asio::io_context& io, int port)
    : io_(io),
      acceptor_(io, boost::asio::ip::tcp::endpoint(boost::asio::ip::tcp::v4(), port)),
      nextClientId_(1) {}

SSocket::~SSocket() {
    close();
}

void SSocket::startAccept() {
    auto socket = std::make_shared<boost::asio::ip::tcp::socket>(io_);
    acceptor_.async_accept(*socket, [this, socket](const boost::system::error_code& ec) {
        if (!ec) {
            handleAccept(socket);
        } else {
            std::cerr << "Accept error: " << ec.message() << "\n";
        }
        // tiếp tục accept các client khác
        startAccept();
    });
}

void SSocket::handleAccept(std::shared_ptr<boost::asio::ip::tcp::socket> socket) {
    auto session = std::make_shared<Session>();
    session->id = nextClientId_++;
    session->socket = socket;
    session->readBuffer.resize(1024);

    {
        std::lock_guard<std::mutex> lock(sessionMutex_);
        sessions_[session->id] = session;
    }

    std::cout << "New client connected, id=" << session->id << "\n";
    doRead(session);
}

void SSocket::doRead(std::shared_ptr<Session> session) {
    session->socket->async_read_some(boost::asio::buffer(session->readBuffer),
        [this, session](const boost::system::error_code& ec, std::size_t len) {
            if (!ec) {
                SocketBuffer buf(session->readBuffer.begin(), session->readBuffer.begin() + len);
                if (onMessageHandler_) {
                    onMessageHandler_(session->id, buf);
                }
                doRead(session); // tiếp tục đọc
            } else if (ec == boost::asio::error::eof) {
                std::cout << "Client " << session->id << " disconnected\n";
                std::lock_guard<std::mutex> lock(sessionMutex_);
                sessions_.erase(session->id);
            } else {
                std::cerr << "Read error: " << ec.message() << "\n";
                std::lock_guard<std::mutex> lock(sessionMutex_);
                sessions_.erase(session->id);
            }
        });
}

void SSocket::doWrite(std::shared_ptr<Session> session, const SocketBuffer& buffer) {
    boost::asio::async_write(*session->socket, boost::asio::buffer(buffer),
        [session](const boost::system::error_code& ec, std::size_t /*len*/) {
            if (ec) {
                std::cerr << "Write error (client " << session->id << "): " << ec.message() << "\n";
            }
        });
}

bool SSocket::send(const SocketBuffer& buffer) {
    std::lock_guard<std::mutex> lock(sessionMutex_);
    for (auto& kv : sessions_) {
        doWrite(kv.second, buffer);
    }
    return true;
}

SocketBuffer SSocket::receive() {
    // Server thường không dùng receive blocking, chỉ async
    return {};
}

void SSocket::close() {
    std::lock_guard<std::mutex> lock(sessionMutex_);
    for (auto& kv : sessions_) {
        boost::system::error_code ec;
        kv.second->socket->close(ec);
    }
    sessions_.clear();
}

void SSocket::setOnMessageHandler(std::function<void(int clientId, const SocketBuffer&)> handler) {
    onMessageHandler_ = std::move(handler);
}
