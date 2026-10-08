#include "SSocket.h"
#include <iostream>
#include <pair>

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
    static uint8_t lengthMessage = 0;
    static uint8_t currentLength = 0;
    session->socket->async_read_some(asio::buffer(session->readBuffer),
        [this, session](const system::error_code& ec, std::size_t len) {
            if (!ec) {
                SocketBuffer buf(session->readBuffer.begin(), session->readBuffer.begin() + len);
                lengthMessage = buf[0];
                currentLength += buf.size();
                if(lengthMessage == buf.size()) {

                }
                // chọn handler theo service (ví dụ dựa vào header trong buf)
                auto {serviceId, type} = parseServiceId(buf); // bạn tự định nghĩa
                if(serviceId == 0) {
                    std::cout << "Invalide value service ID\n";
                    return;
                }

                switch (type) {
                case 1: {
                    auto it = serviceHandlers_.find(serviceId);
                    if (it != serviceHandlers_.end()) {
                        it->second->Transact(buf);
                    }
                    break;
                }
                case 2: {
                    auto it = serviceHandlers_.find(serviceId);
                    if (it != serviceHandlers_.end()) {
                        it->second->onTransact(buf);
                    }
                    break;
                }
                default:
                    break;
                }
                // ngay đoạn này có thể phân biệt API call hay event call back
                /* Nhưng mà map của mk chỉ map 1 service ID vs 1 call back, case API call thì nên sao nhỉ
                    à tạo mẹ 1 hàm transact nữa là hợp lý, xong bắt thằng kế thừa ghi đè là được, sẽ gọi API tương ứng, và
                    đoạn này nên có cơ chế bảo vệ tài nguyên dùng chung giữa các thread
                    thế thì hàm set của nợ kia mình cũng tạo onTransact chứ k cần dùng function poiter hay lamda function nữa
                */
                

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
    asio::async_write(*session->socket, asio::buffer(buffer),
        [session](const system::error_code& ec, std::size_t /*len*/) {
            if (ec) {
                std::cerr << "Write error (client " << session->id << "): " << ec.message() << "\n";
            }
        });
}

void SSocket::doWriteSync(std::shared_ptr<Session> session, const SocketBuffer& buffer) {
    system::error_code ec;
    asio::write(*session->socket, asio::buffer(buffer), ec);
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


// Just temporary function to parse service id from buffer -> will be improved later
// giả sử SocketBuffer = std::vector<uint8_t>
// Cần phân biệt được đâu là call API, đâu là Callback Register
pair<uint32_t, uint8_t> SSocket::parseServiceId(const SocketBuffer& buf) {
    if (buf.empty() || buf.size() < 5) {
        return {0, 0};
    }

    // byte đầu tiên là service code
    std::uint32_t code =
                (static_cast<uint32_t>(buf[1]) << 24) |
                (static_cast<uint32_t>(buf[2]) << 16) |
                (static_cast<uint32_t>(buf[3]) << 8) |
                (static_cast<uint32_t>(buf[4]));
    uint8_t type = buf[5];
    return {code, type};
}