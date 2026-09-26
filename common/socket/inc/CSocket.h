#pragma once
#include "Socket.h"
#include <string>

class CSocket : public Socket {
public:
    CSocket();
    ~CSocket();

    bool connect(const std::string& address, int port) override;
    bool send(const SocketBuffer& buffer) override;
    SocketBuffer receive() override;
    void close() override;
    void setOnMessageHandler(std::function<void(const SocketBuffer&)> handler);
private:
    boost::asio::ip::tcp::socket socket_;
    boost::asio::io_context& io_;
    std::function<void(const SocketBuffer&)> onMessageHandler_;

    // Buffer cho đọc dữ liệu
    std::vector<uint8_t> readBuffer_;

    // Hàm nội bộ để đọc async
    void doRead();
    void doWrite(const SocketBuffer& buffer);
};