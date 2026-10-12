#include "SSocket.h"
#include <iostream>
#include <pair>
#include <vector>

SSocket::SSocket(asio::io_context& io, int port)
    : io_(io),
      acceptor_(io, asio::ip::tcp::endpoint(asio::ip::tcp::v4(), port)),
      nextClientId_(1) {}

SSocket::~SSocket() {
    close();
}

void SSocket::startAccept() {
    auto socket = std::make_shared<asio::ip::tcp::socket>(io_);
    acceptor_.async_accept(*socket, [this, socket](const system::error_code& ec) {
        if (!ec) {
            handleAccept(socket);
        } else {
            std::cerr << "Accept error: " << ec.message() << "\n";
        }
        // tiếp tục accept các client khác
        startAccept();
    });
}

void SSocket::handleAccept(std::shared_ptr<asio::ip::tcp::socket> socket) {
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
    if (!session || !session->socket) {
        return;
    }

    session->socket->async_read_some(asio::buffer(session->readBuffer),
        [this, session](const system::error_code& ec, std::size_t len) {
            if (!ec) {
                if (len == 0) {
                    doRead(session);
                    return;
                }

                SocketBuffer chunk(session->readBuffer.begin(), session->readBuffer.begin() + len);
                if (session->expectedLength == 0 && chunk.size() >= 3 &&
                    chunk[0] == 0xFF && chunk[1] == 0xFE) {
                    session->expectedLength = static_cast<std::size_t>(chunk[2]);
                }

                session->pendingData.insert(session->pendingData.end(), chunk.begin(), chunk.end());
                session->currentLength += chunk.size();

                if (session->expectedLength != 0 && session->currentLength >= session->expectedLength) {
                    SocketBuffer fullData(session->pendingData.begin(), session->pendingData.end());
                    auto [serviceId, type] = parseServiceId(fullData);

                    if (serviceId == 0 || type == 0) {
                        std::cout << "Invalid value service ID\n";
                        session->pendingData.clear();
                        session->expectedLength = 0;
                        session->currentLength = 0;
                        doRead(session);
                        return;
                    }

                    auto it = serviceHandlers_.find(serviceId);
                    if (it != serviceHandlers_.end()) {
                        SocketBuffer callbackData(fullData.begin() + 8, fullData.end());
                        switch (type) {
                        case 1:
                            it->second->Transact(callbackData);
                            break;
                        case 2:
                            it->second->onTransact(callbackData);
                            break;
                        default:
                            break;
                        }
                    }

                    session->pendingData.clear();
                    session->expectedLength = 0;
                    session->currentLength = 0;
                }

                doRead(session);
            } else if (ec == asio::error::eof) {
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
    asio::async_write(*session->socket,
        asio::buffer(buffer.data(), buffer.size()),
        [session](const system::error_code& ec, std::size_t /*len*/) {
            if (ec) {
                std::cerr << "Write error (client " << session->id << "): " << ec.message() << "\n";
            }
        });
}

void SSocket::doWriteSync(std::shared_ptr<Session> session, const SocketBuffer& buffer) {
    system::error_code ec;
    asio::write(*session->socket, asio::buffer(buffer.data(), buffer.size()), ec);
    if (ec) {
        std::cerr << "Write error (client " << session->id << "): " << ec.message() << "\n";
    }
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
        system::error_code ec;
        kv.second->socket->close(ec);
    }
    sessions_.clear();
}

void SSocket::registerServiceHandler(uint32_t serviceID,
    std::unique_ptr<ICallbackFunc> onTransact) {
    serviceHandlers_[serviceID] = std::move(onTransact);
}


// Protocol layout:
// 0..1: message boundary marker
// 2: full length
// 3..6: service ID
// 7: type
// 8: method ID
// 9..end: payload
std::pair<uint32_t, uint8_t> SSocket::parseServiceId(const SocketBuffer& buf) {
    if (buf.empty() || buf.size() < 9) {
        return {0, 0};
    }

    std::uint32_t code =
        (static_cast<uint32_t>(buf[3]) << 24) |
        (static_cast<uint32_t>(buf[4]) << 16) |
        (static_cast<uint32_t>(buf[5]) << 8) |
        (static_cast<uint32_t>(buf[6]));
    uint8_t type = buf[7];
    return {code, type};
}