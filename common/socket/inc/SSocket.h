#pragma once
#include "Socket.h"
#include "SocketBuffer.h"
#include "ICallBackFunc.h"
#include <boost/asio.hpp>
#include <functional>
#include <memory>
#include <unordered_map>
#include <mutex>
#include <utility>


struct ParsedMessage {
    std::string destination;
    std::string source;
    uint32_t serviceID;
    uint8_t type;
    uint8_t methodID;
    SocketBuffer payload;
};

class SSocket : public Socket {
public:
    SSocket(asio::io_context& io, int port);
    ~SSocket();

    bool connect(const std::string& address, int port) override { return false; }

    void startAccept();
    bool send(const SocketBuffer& buffer) override;

    SocketBuffer receive() override;

    void close() override;

    void registerServiceHandler(uint32_t serviceID,
        std::unique_ptr<ICallbackFunc> onTransact);
    std::pair<uint32_t, uint8_t> parseServiceId(const SocketBuffer& buf);
private:
    asio::ip::tcp::acceptor acceptor_;
    asio::io_context& io_;
    std::function<void(int, const SocketBuffer&)> onMessageHandler_;
    std::unordered_map<uint32_t, std::unique_ptr<ICallbackFunc>> serviceHandlers_;

    struct Session {
        int id;
        std::shared_ptr<asio::ip::tcp::socket> socket;
        std::vector<uint8_t> readBuffer;
        std::vector<uint8_t> pendingData;
        std::size_t expectedLength = 0;
        std::size_t currentLength = 0;
    };

    std::unordered_map<int, std::shared_ptr<Session>> sessions_;
    std::mutex sessionMutex_;
    int nextClientId_;

    void handleAccept(std::shared_ptr<asio::ip::tcp::socket> socket);
    void doRead(std::shared_ptr<Session> session);
    void doWrite(std::shared_ptr<Session> session, const SocketBuffer& buffer);
    void doWriteSync(std::shared_ptr<Session> session, const SocketBuffer& buffer);
};