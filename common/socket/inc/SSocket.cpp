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

void SSocket::doRead(std::shared_ptr<Session> session) {
    if (!session || !session->socket) {
        return;
    }

    session->socket->async_read_some(asio::buffer(session->readBuffer),
        const system::error_code& ec, std::size_t len {
            if (!ec) {
                if (len == 0) {
                    doRead(session);
                    return;
                }

                // chunk nen là vector<uint8_t> rồi mới sử dụng parseMessage, fullData cũng vậy
                std::vector<uint8_t> chunk(session->readBuffer.begin(), session->readBuffer.begin() + len);

                session->pendingData.insert(session->pendingData.end(), chunk.begin(), chunk.end());

                while (true) {
                    if (session->pendingData.size() < 4) {
                        break;
                    }

                    if (session->pendingData[0] != 0xFF ||
                        session->pendingData[1] != 0xFE) {
                        std::cout << "Invalid packet header\n";
                        session->pendingData.clear();
                        break;
                    }

                    uint16_t packetLength =
                        (static_cast<uint16_t>(session->pendingData[2]) << 8) |
                        static_cast<uint16_t>(session->pendingData[3]);

                    if (session->pendingData.size() < packetLength) {
                        break;
                    }

                    std::vector<uint8_t> fullData(
                        session->pendingData.begin(),
                        session->pendingData.begin() + packetLength);

                    ParsedMessage msg = parseMessage(fullData);

                    uint32_t serviceId = msg.serviceID;
                    uint8_t type = msg.type;

                    if (serviceId == 0 || type == 0) {
                        std::cout << "Invalid value service ID\n";
                    } else {
                        auto it = serviceHandlers_.find(serviceId);

                        if (it != serviceHandlers_.end()) {
                            switch (type) {
                            case 1:
                                it->second->Transact(msg.payload);
                                break;

                            case 2:
                                it->second->onTransact(msg.payload);
                                break;

                            default:
                                break;
                            }
                        }
                    }

                    // Xóa đúng packet vừa xử lý,
                    // dữ liệu dư giữ lại cho packet tiếp theo
                    session->pendingData.erase(
                        session->pendingData.begin(),
                        session->pendingData.begin() + packetLength);
                }

                doRead(session);
            } else if (ec == asio::error::eof) {
                std::cout << "Driver disconnected\n";
            } else {
                std::cerr << "Read error: " << ec.message() << "\n";
            }
        });
}

void SSocket::doWrite(
    std::shared_ptr<Session> session,
    const ParsedMessage& message) {

    auto buffer = std::make_shared<std::vector<uint8_t>>(packingData(message));

    asio::async_write(
        *session->socket,
        asio::buffer(buffer->data(), buffer->size()),
        const system::error_code& ec,
                          std::size_t /*len*/ 
        {
            if (ec) {
                std::cerr << "Write error: "
                          << ec.message()
                          << "\n";
            }
        });
}

void SSocket::doWriteSync(std::shared_ptr<Session> session, const ParsedMessage& message) {
    std::vector<uint8_t> buffer = packingData(message);

    system::error_code ec;

    asio::write(*session->socket, asio::buffer(buffer.data(), buffer.size()), ec);

    if (ec) {
        std::cerr << "Write error: "
                  << ec.message()
                  << "\n";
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


SocketBuffer packingData(const ParsedMessage& msg) {
    SocketBuffer buffer;

    // marker
    buffer.push_back(0xFF);
    buffer.push_back(0xFE);

    // placeholder length
    buffer.push_back(0x00);
    buffer.push_back(0x00);

    // destination (16 bytes)
    std::string dest = msg.destination;
    dest.resize(16, '\0');
    buffer.insert(buffer.end(), dest.begin(), dest.end());

    // source (16 bytes)
    std::string src = msg.source;
    src.resize(16, '\0');
    buffer.insert(buffer.end(), src.begin(), src.end());

    // serviceID (big endian)
    buffer.push_back((msg.serviceID >> 24) & 0xFF);
    buffer.push_back((msg.serviceID >> 16) & 0xFF);
    buffer.push_back((msg.serviceID >> 8) & 0xFF);
    buffer.push_back(msg.serviceID & 0xFF);

    // type
    buffer.push_back(msg.type);

    // methodID
    buffer.push_back(msg.methodID);

    // payload
    buffer.insert(
        buffer.end(),
        msg.payload.begin(),
        msg.payload.end());

    // update length
    uint16_t length = static_cast<uint16_t>(buffer.size());

    buffer[2] = (length >> 8) & 0xFF;
    buffer[3] = length & 0xFF;

    return buffer;
}


// Protocol layout:
// 0..1: message boundary marker
// 2: full length
// 3..6: service ID
// 7: type
// 8: method ID
// 9..end: payload

ParsedMessage parseMessage(const std::vector<uint8_t>& data)
{
    constexpr size_t HEADER_SIZE = 42;

    if (data.size() < HEADER_SIZE)
    {
        throw std::runtime_error("Message too short");
    }

    ParsedMessage msg;

    msg.destination.assign(
        reinterpret_cast<const char*>(&data[4]),
        16);

    auto pos = msg.destination.find('\0');
    if (pos != std::string::npos)
    {
        msg.destination.resize(pos);
    }

    msg.source.assign(
        reinterpret_cast<const char*>(&data[20]),
        16);

    pos = msg.source.find('\0');
    if (pos != std::string::npos)
    {
        msg.source.resize(pos);
    }

    msg.serviceID =
        (static_cast<uint32_t>(data[36]) << 24) |
        (static_cast<uint32_t>(data[37]) << 16) |
        (static_cast<uint32_t>(data[38]) << 8)  |
        static_cast<uint32_t>(data[39]);

    msg.type = data[40];
    msg.methodID = data[41];

    msg.payload.assign(
        data.begin() + HEADER_SIZE,
        data.end());

    return msg;
}
