#define IPC_LOG_SERVICE "custom_service"
#define IPC_LOG_CLASS "CustomClass"
#include <ipc/log/Log.h>

void logCustomMetadata() {
    ipc::log::Trace trace;
    trace.caller = 2;
    trace.request = 37;
    IPC_LOG_INFO_CTX(trace, "Custom metadata " << 42);
}

// Verify fallback metadata independently of the caller's file definitions.
#undef IPC_LOG_SERVICE
#undef IPC_LOG_CLASS
#define IPC_LOG_SERVICE ""
#define IPC_LOG_CLASS "Unknown"
void logFallbackMetadata() {
    IPC_LOG_INFO("Default metadata");
}
