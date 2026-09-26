#pragma once
#include "asio.hpp"
#include <memory>
#include <unordered_map>
#include <string>
#include <vector>

struct Session {
    int id;
    std::string serviceName;
    std::shared_ptr<asio::ip::tcp::socket> socket;
};

class Driver {
public:
    Driver(asio::io_context& io, int listenPort);
    void start();

private:
    void startAccept();
    void doRead(std::shared_ptr<Session> session);
    void handleMessage(std::shared_ptr<Session> session, const std::string& msg);
    void registerService(std::shared_ptr<Session> session, const std::string& name);
    void unregisterService(const std::string& name);
    void sendToService(const std::string& serviceName, const std::string& msg);

    asio::io_context& io_;
    asio::ip::tcp::acceptor acceptor_;
    int nextClientId_;
    std::unordered_map<int, std::shared_ptr<Session>> sessions_;
    std::unordered_map<std::string, int> registry_;
};
