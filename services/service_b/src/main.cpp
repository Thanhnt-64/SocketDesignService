#define IPC_LOG_SERVICE "service_b"
#define IPC_LOG_CLASS "Main"
#include "ServiceB.h"
#include "Log.h"
#include "Process.h"
#include <csignal>
#include <iostream>
int main(int argc, char** argv) {
    try {
        ipc::log::Config logConfig;
        logConfig.service = "service_b";
        ipc::log::Logger::instance().configure(logConfig);
        IPC_LOG_INFO("Process started");
        const auto raw = argc > 1 ? std::stoul(argv[1]) : 9000;
        if (raw > 65535)
            throw std::invalid_argument("invalid port");
        const auto port = static_cast<unsigned short>(raw);
        demo::Process process;
        auto service = std::make_shared<demo::ServiceB>(process.endpoint);
        auto adapter = std::make_shared<demo::Stub>(service);
        process.endpoint
            ->bind(demo::serviceB,
                   std::make_shared<ipc::rpc::Stub>(adapter, process.business.get_executor()))
            .get()
            .value();
        std::weak_ptr<demo::ServiceB> weak = service;
        process.endpoint
            ->setEventHandler(
                process.business.get_executor(),
                [weak](const ipc::ProtocolMessage& event) {
                    if (!event.source && !event.service &&
                        event.operation ==
                            static_cast<ipc::OperationId>(ipc::DriverOperation::PeerDisconnected))
                        if (auto service = weak.lock())
                            service->peerDisconnected(
                                ipc::ControlCodec::decodeEndpoint(event.payload));
                })
            .get()
            .value();
        demo::connect(process, port, demo::serviceB, "demo.b");
        std::promise<void> stopped;
        auto future = stopped.get_future();
        asio::signal_set signals(process.io, SIGINT, SIGTERM);
        signals.async_wait([&](auto ec, int) {
            if (!ec)
                stopped.set_value();
        });
        std::cout << "READY service_b " << process.endpoint->identity() << std::endl;
        future.get();
        process.stop();
        return 0;
    } catch (const std::exception& error) {
        IPC_LOG_ERROR(error.what());
        std::cerr << "service_b: " << error.what() << '\n';
        return 1;
    }
}
