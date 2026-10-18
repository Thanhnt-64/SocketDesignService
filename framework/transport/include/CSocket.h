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
    void setServiceName(std::string name) {
        serviceName = name;
    }

    std::string getServiceByName(){
        return serviceName;
    }
private:
    asio::ip::tcp::socket socket_;
    asio::io_context& io_;
    std::function<void(const SocketBuffer&)> onMessageHandler_;

    // Buffer cho đọc dữ liệu
    std::vector<uint8_t> readBuffer_;

    // Hàm nội bộ để đọc async
    void doRead();
    void doWrite(const SocketBuffer& buffer);
    std::string serviceName;
};