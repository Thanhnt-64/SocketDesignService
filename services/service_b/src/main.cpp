#define IPC_LOG_SERVICE "service_b"
#include "Application.h"
#include "ServiceB.h"
#include "ServiceBApi.h"

int main(int argc, char** argv) {
    return ipc::rpc::runService<demo::b::Api, demo::b::ServiceB>(
        argc, argv, "service_b");
}
