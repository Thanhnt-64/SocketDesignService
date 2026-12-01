#define IPC_LOG_SERVICE "driver"
#define IPC_LOG_CLASS "Main"
#include "Driver.h"
#include "Log.h"
#include <csignal>
#include <iostream>
#include <thread>
int main(int argc, char** argv) {
    try {
        ipc::log::Config logConfig;
        logConfig.service = "driver";
        ipc::log::Logger::instance().configure(logConfig);
        IPC_LOG_INFO("Process started");
        unsigned long port = argc > 1 ? std::stoul(argv[1]) : 9000;
        if (port > 65535)
            throw std::invalid_argument("invalid port");
        asio::io_context io;
        auto driver = ipc::Driver::create(
            io, {asio::ip::address_v4::loopback(), static_cast<unsigned short>(port)});
        asio::signal_set signals(io, SIGINT, SIGTERM);
        signals.async_wait([driver](auto ec, int) {
            if (!ec)
                driver->stop();
        });
        driver->start();
        std::cout << "READY driver " << driver->localEndpoint().port() << std::endl;
        std::thread worker([&] { io.run(); });
        io.run();
        worker.join();
        return 0;
    } catch (const std::exception& error) {
        IPC_LOG_ERROR(error.what());
        std::cerr << "driver: " << error.what() << '\n';
        return 1;
    }
}
