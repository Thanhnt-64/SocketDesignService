#include "CSocket.h"
#include <iostream>

CSocket::CSocket()
    : io_( *(new asio::io_context()) ), // tạo io_context riêng
      socket_(io_),
      readBuffer_(1024) {}

CSocket::~CSocket() {
    close();
    delete &io_; // giải phóng io_context
}

bool CSocket::connect(const std::string& address, int port) {
    try {
        asio::ip::tcp::resolver resolver(io_);
        auto endpoints = resolver.resolve(address, std::to_string(port));
        asio::connect(socket_, endpoints);
        doRead(); // bắt đầu đọc bất đồng bộ
        return true;
    } catch (std::exception& e) {
        std::cerr << "Connect error: " << e.what() << "\n";
        return false;
    }
}

bool CSocket::send(const SocketBuffer& buffer) {
    try {
        doWrite(buffer);
        return true;
    } catch (std::exception& e) {
        std::cerr << "Send error: " << e.what() << "\n";
        return false;
    }
}

SocketBuffer CSocket::receive() {
    // Blocking receive (ít dùng, vì ta đã có async)
    SocketBuffer buf;
    try {
        std::vector<uint8_t> tmp(1024);
        std::size_t len = socket_.read_some(asio::buffer(tmp));
        buf.assign(tmp.begin(), tmp.begin() + len);
    } catch (std::exception& e) {
        std::cerr << "Receive error: " << e.what() << "\n";
    }
    return buf;
}

void CSocket::close() {
    if (socket_.is_open()) {
        std::error_code ec;
        socket_.close(ec);
    }
}

void CSocket::setOnMessageHandler(std::function<void(const SocketBuffer&)> handler) {
    onMessageHandler_ = std::move(handler);
}

void CSocket::doRead() {
    socket_.async_read_some(asio::buffer(readBuffer_),
        [this](const std::error_code& ec, std::size_t len) {
            if (!ec) {
                SocketBuffer buf(readBuffer_.begin(), readBuffer_.begin() + len);
                if (onMessageHandler_) {
                    onMessageHandler_(buf);
                }
                doRead(); // tiếp tục đọc
            } else if (ec == asio::error::eof) {
                std::cout << "Connection closed by peer\n";
            } else {
                std::cerr << "Read error: " << ec.message() << "\n";
            }
        });
}

// DDoanj nay them source -> get port -> source
// Xet luon ca destination nha
void CSocket::doWrite(const SocketBuffer& buffer) {
    asio::async_write(socket_, asio::buffer(buffer),
        [](const std::error_code& ec, std::size_t /*len*/) {
            if (ec) {
                std::cerr << "Write error: " << ec.message() << "\n";
            }
        });
}
