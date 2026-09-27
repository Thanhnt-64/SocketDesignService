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

                // chọn handler theo service (ví dụ dựa vào header trong buf)
                std::string serviceId = parseServiceId(buf); // bạn tự định nghĩa
                auto it = serviceHandlers_.find(serviceId);
                if (it != serviceHandlers_.end()) {
                    it->second(session->id, buf);
                }

                doRead(session);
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

void SSocket::registerServiceHandler(const std::string& name,
    std::function<void(int, const SocketBuffer&)> handler) {
    serviceHandlers_[name] = std::move(handler);
}


// Just temporary function to parse service id from buffer -> will be improved later
// giả sử SocketBuffer = std::vector<uint8_t>
std::string SSocket::parseServiceId(const SocketBuffer& buf) {
    if (buf.empty()) {
        return "unknown";
    }

    // byte đầu tiên là service code
    uint8_t code = buf[0];
    switch (code) {
        case 1: return "ServiceA";
        case 2: return "ServiceB";
        default: return "unknown";
    }
}