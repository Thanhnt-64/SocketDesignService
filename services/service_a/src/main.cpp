#define IPC_LOG_SERVICE "service_a"
#include "Application.h"
#include "ServiceA.h"
#include "ServiceAApi.h"

int main(int argc, char** argv) {
    const auto mode = argc > 2 ? std::string(argv[2]) : "--test";
    const auto name = argc > 3 ? argv[3] : demo::a::name;
    return ipc::rpc::runService<demo::a::Api, demo::a::ServiceA>(
        argc, argv, "service_a", name, [&](ipc::rpc::Binder binder) {
            demo::a::ServiceA::run(binder, mode);
        });
}
