#define IPC_LOG_CLASS "Resolver"
#include <ipc/log/Log.h>

int main() {
    ipc::log::Config config;
    config.service = "external_app";
    auto& logger = ipc::log::Logger::instance();
    logger.configure(config);
    IPC_LOG_INFO("Reusable logger is ready");
    const bool flushed = logger.flush();
    logger.shutdown();
    return flushed && logger.stats().errors == 0 ? 0 : 1;
}
