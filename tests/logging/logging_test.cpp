#define IPC_LOG_CLASS "Worker"
#include "Log.h"
#include <iostream>
#include <limits>
#include <thread>
#include <vector>
void logCustomMetadata();
void logFallbackMetadata();
int main(int argc, char** argv) {
    if (argc != 3)
        return 2;
    try {
        const std::string mode = argv[1];
        ipc::log::Config config;
        config.directory = argv[2];
        config.service = "test_" + mode;
        config.maxFileBytes = 8 * 1024 * 1024;
        config.level = ipc::log::Level::Trace;
        if (mode == "rotate") {
            config.maxFileBytes = 2048;
            config.backups = 2;
        }
        if (mode == "pressure")
            config.queueCapacity = 1;
        if (mode == "encoding")
            config.maxMessageBytes = 64;
        if (mode == "off")
            config.level = ipc::log::Level::Off;
        if (mode == "clear") {
            config.maxFileBytes = 2048;
            ipc::log::Logger logger;
            logger.configure(config);
            for (int round = 0; round < 3; ++round) {
                for (int i = 0; i < 15; ++i)
                    logger.write(ipc::log::Level::Info,
                                 "SocketTest",
                                 "Worker",
                                 __func__,
                                 __FILE__,
                                 __LINE__,
                                 "round=" + std::to_string(round) + " " + std::string(400, 'x'));
                if (!logger.flush())
                    return 3;
                std::cout << "READY " << round << std::endl;
                std::string command;
                if (!std::getline(std::cin, command) || command != "continue")
                    return 4;
            }
            logger.shutdown();
            return logger.stats().errors ? 5 : 0;
        }
        if (mode == "metadata") {
            auto& logger = ipc::log::Logger::instance();
            logger.configure(config);
            IPC_LOG_INFO("Process default " << 7);
            logCustomMetadata();
            logFallbackMetadata();
            if (!logger.flush())
                return 3;
            logger.shutdown();
            std::cout << logger.stats().written << " 0\n";
            return 0;
        }
        if (mode == "disabled") {
            config.level = ipc::log::Level::Error;
            auto& logger = ipc::log::Logger::instance();
            logger.configure(config);
            int evaluated = 0;
            IPC_LOG_DEBUG(++evaluated);
            IPC_LOG_ERROR("Only error");
            if (evaluated || !logger.flush())
                return 3;
            logger.shutdown();
            std::cout << logger.stats().written << " 0\n";
            return 0;
        }
        ipc::log::Logger logger;
        logger.configure(config);
        if (mode == "encoding" || mode == "off") {
            logger.write(ipc::log::Level::Info,
                         "test",
                         "Worker",
                         __func__,
                         __FILE__,
                         __LINE__,
                         "tiếng Việt \n invalid=" + std::string(1, char(0xff)));
            logger.write(ipc::log::Level::Info,
                         "test",
                         "Worker",
                         __func__,
                         __FILE__,
                         __LINE__,
                         std::string(63, 'x') + "ệ truncated");
            if (!logger.flush())
                return 4;
            logger.shutdown();
            std::cout << logger.stats().written << " 0\n";
            return 0;
        }
        const int count = mode == "pressure" ? 2000 : mode == "rotate" ? 15 : 200;
        std::vector<std::thread> workers;
        for (int t = 0; t < 4; ++t)
            workers.emplace_back([&, t] {
                for (int i = 0; i < count; ++i) {
                    const auto id = static_cast<std::uint64_t>(t * count + i + 1);
                    logger.write(
                        ipc::log::Level::Info,
                        "rpc",
                        "Worker",
                        __func__,
                        __FILE__,
                        __LINE__,
                        "row=" + std::to_string(id) + " quotes=\" slash=\\ newline=\n tiếng Việt " +
                            std::string(100, 'x'),
                        ipc::log::Trace{std::numeric_limits<std::uint64_t>::max(), id, 1, 2, 7, 9});
                }
            });
        for (auto& worker : workers)
            worker.join();
        if (!logger.flush())
            return 4;
        logger.shutdown();
        const auto stats = logger.stats();
        if (stats.errors)
            return 5;
        std::cout << stats.written << ' ' << stats.dropped << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
