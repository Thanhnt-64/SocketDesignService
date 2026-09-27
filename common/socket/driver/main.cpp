#include "Driver.h"
#include "asio.hpp"
#include <thread>
#include <chrono>
#include <iostream>

int main() {
    asio::io_context io;

    // Khởi động Driver (server lắng nghe port 9000)
    Driver driver(io, 9000);
    driver.start();

    // Chạy io_context trong thread riêng cho server
    std::thread ioThread([&io]() { io.run(); });

    // ---- Service A client ----
    asio::io_context clientIoA;
    asio::ip::tcp::socket socketA(clientIoA);
    asio::ip::tcp::resolver resolverA(clientIoA);
    auto endpointsA = resolverA.resolve("127.0.0.1", "9000");
    asio::connect(socketA, endpointsA);

    // Đăng ký ServiceA
    std::string regA = "REGISTER:ServiceA";
    asio::write(socketA, asio::buffer(regA));

    // ---- Service B client ----
    asio::io_context clientIoB;
    asio::ip::tcp::socket socketB(clientIoB);
    asio::ip::tcp::resolver resolverB(clientIoB);
    auto endpointsB = resolverB.resolve("127.0.0.1", "9000");
    asio::connect(socketB, endpointsB);

    // Đăng ký ServiceB
    std::string regB = "REGISTER:ServiceB";
    asio::write(socketB, asio::buffer(regB));

    // Đăng ký callback đọc bất đồng bộ cho ServiceB
    auto bufB = std::make_shared<std::vector<char>>(1024);
    socketB.async_read_some(asio::buffer(*bufB),
        [bufB](const std::error_code& ec, std::size_t len) {
            if (!ec) {
                std::string msg(bufB->data(), len);
                std::cout << "ServiceB received: " << msg << "\n";
            } else {
                std::cerr << "ServiceB read error: " << ec.message() << "\n";
            }
        });

    // Chạy io_context của ServiceB trong thread riêng
    std::thread ioThreadB([&clientIoB]() { clientIoB.run(); });

    // ---- ServiceA gửi message tới ServiceB ----
    std::string toMsg = "TO:ServiceB:Hello from ServiceA";
    asio::write(socketA, asio::buffer(toMsg));

    // Chờ một chút để Driver xử lý và ServiceB nhận
    std::this_thread::sleep_for(std::chrono::seconds(3));

    ioThread.join();
    ioThreadB.join();
}
