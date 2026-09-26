#include "Driver.h"
#include "asio.hpp"
#include <thread>
#include <chrono>

int main() {
    asio::io_context io;

    // Khởi động Driver (server lắng nghe port 9000)
    Driver driver(io, 9000);
    driver.start();

    // Chạy io_context trong thread riêng
    std::thread ioThread([&io]() { io.run(); });

    // Giả lập một service client connect tới Driver
    asio::io_context clientIo;
    asio::ip::tcp::socket clientSocket(clientIo);
    asio::ip::tcp::resolver resolver(clientIo);
    auto endpoints = resolver.resolve("127.0.0.1", "9000");
    asio::connect(clientSocket, endpoints);

    // Gửi REGISTER message
    std::string regMsg = "REGISTER:ServiceA";
    asio::write(clientSocket, asio::buffer(regMsg));

    // Gửi TO message (giả sử muốn gửi cho ServiceB)
    std::string toMsg = "TO:ServiceB:Hello from ServiceA";
    asio::write(clientSocket, asio::buffer(toMsg));

    // Chờ một chút để Driver xử lý
    std::this_thread::sleep_for(std::chrono::seconds(3));
}