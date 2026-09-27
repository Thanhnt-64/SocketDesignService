#pragma once
#pragma once
#include "Socket.h"
#include "SocketBuffer.h"
#include <boost/asio.hpp>
#include <functional>
#include <memory>
#include <unordered_map>
#include <mutex>
#include "android/Looper.h"

class SSocket : public Socket {
public:
    SSocket(boost::asio::io_context& io, int port, Looper& looper = Looper{});
    ~SSocket();

    bool connect(const std::string& address, int port) override { return false; }

    void startAccept();
    Looper& looper() { return looper_; }
    bool send(const SocketBuffer& buffer) override;

    SocketBuffer receive() override;

    void close() override;

    // Đăng ký callback khi có message từ client
    void registerServiceHandler(const std::string& name,
        std::function<void(int, const SocketBuffer&)> handler);
    std::string parseServiceId(const SocketBuffer& buf);
private:
    boost::asio::ip::tcp::acceptor acceptor_;
    boost::asio::io_context& io_;
    std::function<void(int, const SocketBuffer&)> onMessageHandler_;
    std::unordered_map<std::string, std::function<void(int, const SocketBuffer&)>> serviceHandlers_;

    // Quản lý nhiều client
    struct Session {
        int id;
        std::shared_ptr<boost::asio::ip::tcp::socket> socket;
        std::vector<uint8_t> readBuffer;
    };

    std::unordered_map<int, std::shared_ptr<Session>> sessions_;
    std::mutex sessionMutex_;
    int nextClientId_;

    Looper looper_;
    void handleAccept(std::shared_ptr<boost::asio::ip::tcp::socket> socket);
    void doRead(std::shared_ptr<Session> session);
    void doWrite(std::shared_ptr<Session> session, const SocketBuffer& buffer);
};