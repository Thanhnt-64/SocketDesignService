#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <fstream>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>

namespace ipc::log {
enum class Level { Trace, Debug, Info, Warn, Error, Off };
const char* name(Level) noexcept;
Level parseLevel(std::string_view);
struct Trace {
    std::uint64_t caller = 0, request = 0, source = 0, destination = 0, service = 0, operation = 0;
};
struct Config {
    std::string service = "process";
    std::string directory = "logs";
    Level level = Level::Info;
    std::size_t queueCapacity = 4096;
    std::size_t maxFileBytes = 10 * 1024 * 1024;
    unsigned backups = 5;
    std::size_t maxMessageBytes = 8192;
    bool console = false;
};
struct Stats {
    std::uint64_t written, dropped, errors;
};
class Logger {
  public:
    Logger() noexcept;
    ~Logger();
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;
    static Logger& instance();
    // Configure before logging/starting application threads. Lazy default is also supported.
    // Environment overrides: IPC_LOG_DIR, IPC_LOG_LEVEL, IPC_LOG_CONSOLE.
    void configure(Config);
    bool enabled(Level level) const noexcept;
    void write(Level,
               std::string_view module,
               std::string_view component,
               const char* function,
               const char* file,
               int line,
               std::string message,
               std::optional<Trace> trace = {},
               std::string_view service = {}) noexcept;
    bool flush(); // Blocking barrier: call from application/shutdown, not I/O callbacks.
    void shutdown() noexcept;
    Stats stats() const noexcept;
    std::string path() const;

  private:
    struct Record {
        Level level;
        std::string module, component, function, file, message, tid, service;
        int line;
        std::optional<Trace> trace;
        std::chrono::system_clock::time_point time;
        std::uint64_t sequence;
    };
    void startLocked(Config);
    void run() noexcept;
    std::string encode(const Record&) const;
    void output(const Record&);
    void rotate();
    mutable std::mutex mutex_;
    std::mutex lifecycle_;
    std::condition_variable ready_, drained_;
    Config config_;
    std::deque<Record> queue_;
    std::thread writer_;
    std::ofstream file_;
    std::string path_;
    std::size_t fileBytes_ = 0;
    std::uint64_t next_ = 0, completed_ = 0;
    bool started_ = false, stopping_ = false;
    std::atomic<bool> terminal_{false}, failed_{false};
    std::atomic<Level> level_{Level::Info};
    std::atomic<std::uint64_t> written_{0}, dropped_{0}, errors_{0};
};
} // namespace ipc::log

// Define these in a .cpp before including this header. Empty service uses Config.service.
#ifndef IPC_LOG_SERVICE
#define IPC_LOG_SERVICE ""
#endif
#ifndef IPC_LOG_CLASS
#define IPC_LOG_CLASS "Unknown"
#endif

#define IPC_LOG_IMPL(level, component, trace, expression)                                          \
    do {                                                                                           \
        auto& ipc_logger_ = ::ipc::log::Logger::instance();                                        \
        if (ipc_logger_.enabled(level)) {                                                          \
            try {                                                                                  \
                std::ostringstream ipc_text_;                                                      \
                ipc_text_ << expression;                                                           \
                ipc_logger_.write(level,                                                           \
                                  "SocketTest",                                                    \
                                  component,                                                       \
                                  __func__,                                                        \
                                  __FILE__,                                                        \
                                  __LINE__,                                                        \
                                  ipc_text_.str(),                                                 \
                                  trace,                                                           \
                                  IPC_LOG_SERVICE);                                                \
            } catch (...) {                                                                        \
            }                                                                                      \
        }                                                                                          \
    } while (false)
#define IPC_LOG_TRACE(e) IPC_LOG_IMPL(::ipc::log::Level::Trace, IPC_LOG_CLASS, std::nullopt, e)
#define IPC_LOG_TRACE_CTX(t, e) IPC_LOG_IMPL(::ipc::log::Level::Trace, IPC_LOG_CLASS, t, e)
#define IPC_LOG_TRACE_AS(c, e) IPC_LOG_IMPL(::ipc::log::Level::Trace, c, std::nullopt, e)
#define IPC_LOG_TRACE_AS_CTX(c, t, e) IPC_LOG_IMPL(::ipc::log::Level::Trace, c, t, e)
#define IPC_LOG_DEBUG(e) IPC_LOG_IMPL(::ipc::log::Level::Debug, IPC_LOG_CLASS, std::nullopt, e)
#define IPC_LOG_DEBUG_CTX(t, e) IPC_LOG_IMPL(::ipc::log::Level::Debug, IPC_LOG_CLASS, t, e)
#define IPC_LOG_DEBUG_AS(c, e) IPC_LOG_IMPL(::ipc::log::Level::Debug, c, std::nullopt, e)
#define IPC_LOG_DEBUG_AS_CTX(c, t, e) IPC_LOG_IMPL(::ipc::log::Level::Debug, c, t, e)
#define IPC_LOG_INFO(e) IPC_LOG_IMPL(::ipc::log::Level::Info, IPC_LOG_CLASS, std::nullopt, e)
#define IPC_LOG_INFO_CTX(t, e) IPC_LOG_IMPL(::ipc::log::Level::Info, IPC_LOG_CLASS, t, e)
#define IPC_LOG_INFO_AS(c, e) IPC_LOG_IMPL(::ipc::log::Level::Info, c, std::nullopt, e)
#define IPC_LOG_INFO_AS_CTX(c, t, e) IPC_LOG_IMPL(::ipc::log::Level::Info, c, t, e)
#define IPC_LOG_WARN(e) IPC_LOG_IMPL(::ipc::log::Level::Warn, IPC_LOG_CLASS, std::nullopt, e)
#define IPC_LOG_WARN_CTX(t, e) IPC_LOG_IMPL(::ipc::log::Level::Warn, IPC_LOG_CLASS, t, e)
#define IPC_LOG_WARN_AS(c, e) IPC_LOG_IMPL(::ipc::log::Level::Warn, c, std::nullopt, e)
#define IPC_LOG_WARN_AS_CTX(c, t, e) IPC_LOG_IMPL(::ipc::log::Level::Warn, c, t, e)
#define IPC_LOG_ERROR(e) IPC_LOG_IMPL(::ipc::log::Level::Error, IPC_LOG_CLASS, std::nullopt, e)
#define IPC_LOG_ERROR_CTX(t, e) IPC_LOG_IMPL(::ipc::log::Level::Error, IPC_LOG_CLASS, t, e)
#define IPC_LOG_ERROR_AS(c, e) IPC_LOG_IMPL(::ipc::log::Level::Error, c, std::nullopt, e)
#define IPC_LOG_ERROR_AS_CTX(c, t, e) IPC_LOG_IMPL(::ipc::log::Level::Error, c, t, e)
