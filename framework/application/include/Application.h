#pragma once
#include "Binder.h"
#include "Log.h"
#include <iostream>

namespace ipc::rpc {
// Configure logging before constructing the session. The adapter owns the
// implementation until shutdown, including while reverse calls are in flight.
template<class Api, class Implementation>
int runService(int argc, char** argv, const char* label, const char* name = Api::name,
               std::function<void(Implementation&)> run = {}) {
    try {
        ipc::log::Config config;
        config.service = label;
        ipc::log::Logger::instance().configure(config);
        IPC_LOG_INFO_AS("Main", "Process started");
        const auto port = argc > 1 ? std::stoul(argv[1]) : 9000;
        if (port > 65535)
            throw std::invalid_argument("invalid port");
        Process process;
        Binder binder(process);
        auto service = Implementation::create(binder);
        binder.publish<Api>(static_cast<unsigned short>(port), service, name);
        if (run)
            run(*service);
        else {
            std::cout << "READY " << label << ' ' << process.identity() << std::endl;
            process.waitForSignal();
        }
        return 0;
    } catch (const std::exception& error) {
        IPC_LOG_ERROR_AS("Main", error.what());
        std::cerr << label << ": " << error.what() << '\n';
        return 1;
    }
}
} // namespace ipc::rpc
