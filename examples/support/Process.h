#pragma once
#include "Proxy.h"
#include <thread>
namespace demo {
// Contexts outlive endpoints; business tasks finish while I/O still makes progress.
struct Process {
    asio::io_context io;
    asio::executor_work_guard<asio::io_context::executor_type> work{io.get_executor()};
    asio::thread_pool business{2};
    ipc::rpc::Endpoint::Ptr endpoint = ipc::rpc::Endpoint::create(io);
    std::thread first{[this] { io.run(); }}, second{[this] { io.run(); }};
    bool stopped = false;
    void stop() {
        if (stopped)
            return;
        stopped = true;
        endpoint->clearEventHandler().get().value();
        endpoint->close();
        business.join();
        endpoint.reset();
        work.reset();
        first.join();
        second.join();
    }
    ~Process() {
        stop();
    }
};
inline void
connect(Process& p, unsigned short port, ipc::ServiceId service, const std::string& name) {
    p.endpoint->connect({asio::ip::address_v4::loopback(), port}).get().value();
    ipc::rpc::Proxy driver(p.endpoint, {0, 0});
    driver.call(static_cast<ipc::OperationId>(ipc::DriverOperation::Register),
                ipc::ControlCodec::encodeRegistration({service, name}));
}
inline ipc::ServiceAddress resolve(Process& p, const std::string& name) {
    ipc::rpc::Proxy driver(p.endpoint, {0, 0});
    return ipc::ControlCodec::decodeAddress(
        driver.call(static_cast<ipc::OperationId>(ipc::DriverOperation::Resolve),
                    ipc::ControlCodec::encodeName(name)));
}
} // namespace demo
