#include "Driver.h"
#include <iostream>

Driver::Driver(asio::io_context& io, int listenPort)
    : io_(io),
      acceptor_(io, asio::ip::tcp::endpoint(asio::ip::tcp::v4(), listenPort)),
      nextClientId_(1) {}

void Driver::start() {
    startAccept();
}

void Driver::startAccept() {
    auto socket = std::make_shared<asio::ip::tcp::socket>(io_);
    acceptor_.async_accept(*socket, [this, socket](const std::error_code& ec) {
        if (!ec) {
            auto session = std::make_shared<Session>();
            session->id = nextClientId_++;
            session->socket = socket;
            sessions_[session->id] = session;
            std::cout << "New connection, id=" << session->id << "\n";
            doRead(session);
        }
        startAccept();
    });
}

void Driver::doRead(std::shared_ptr<Session> session) {
    auto buf = std::make_shared<std::vector<char>>(1024);
    session->socket->async_read_some(asio::buffer(*buf),
        [this, session, buf](const std::error_code& ec, std::size_t len) {
        if (!ec) {
            std::string msg(buf->data(), len);
            handleMessage(session, msg);
            doRead(session);
        } else if (ec == asio::error::eof) {
            std::cout << "Connection closed by peer, id=" << session->id << "\n";
            if (!session->serviceName.empty()) {
                unregisterService(session->serviceName);
            }
            sessions_.erase(session->id);
        } else {
            std::cerr << "Read error: " << ec.message() << "\n";
            if (!session->serviceName.empty()) {
                unregisterService(session->serviceName);
            }
            sessions_.erase(session->id);
        }
    });
}

void Driver::handleMessage(std::shared_ptr<Session> session, const std::string& msg) {
    if (msg.rfind("REGISTER:", 0) == 0) {
        std::string name = msg.substr(9);
        registerService(session, name);
    } else if (msg.rfind("UNREGISTER:", 0) == 0) {
        std::string name = msg.substr(11);
        unregisterService(name);
    } else if (msg.rfind("TO:", 0) == 0) {
        auto pos1 = msg.find(':', 3);
        if (pos1 != std::string::npos) {
            std::string target = msg.substr(3, pos1 - 3);
            std::string payload = msg.substr(pos1 + 1);
            sendToService(target, payload);
        }
    }
}

void Driver::registerService(std::shared_ptr<Session> session, const std::string& name) {
    session->serviceName = name;
    registry_[name] = session->id;
    std::cout << "Service registered: " << name << "\n";
}

void Driver::unregisterService(const std::string& name) {
    registry_.erase(name);
    std::cout << "Service unregistered: " << name << "\n";
}

void Driver::sendToService(const std::string& serviceName, const std::string& msg) {
    auto it = registry_.find(serviceName);
    if (it != registry_.end()) {
        int id = it->second;
        auto session = sessions_[id];
        asio::async_write(*session->socket,
            asio::buffer(msg),
            [](const std::error_code& ec, std::size_t /*len*/) {
                if (ec) {
                    std::cerr << "Send error: " << ec.message() << "\n";
                }
            });
    } else {
        std::cerr << "Service not found: " << serviceName << "\n";
    }
}
