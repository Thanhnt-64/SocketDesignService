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
               std::optional<Trace> trace = {}) noexcept;
    bool flush(); // Blocking barrier: call from application/shutdown, not I/O callbacks.
    void shutdown() noexcept;
    Stats stats() const noexcept;
    std::string path() const;

  private:
    struct Record {
        Level level;
        std::string module, component, function, file, message, tid;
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

// component is an explicit class/component tag: C++17 has no portable class-name intrinsic.
// Formatting is lazy and guarded; logging must never throw into an Asio handler.
#define IPC_LOG_IMPL(level, module, component, trace, expression)                                  \
    do {                                                                                           \
        auto& ipc_logger_ = ::ipc::log::Logger::instance();                                        \
        if (ipc_logger_.enabled(level)) {                                                          \
            try {                                                                                  \
                std::ostringstream ipc_text_;                                                      \
                ipc_text_ << expression;                                                           \
                ipc_logger_.write(level,                                                           \
                                  module,                                                          \
                                  component,                                                       \
                                  __func__,                                                        \
                                  __FILE__,                                                        \
                                  __LINE__,                                                        \
                                  ipc_text_.str(),                                                 \
                                  trace);                                                          \
            } catch (...) {                                                                        \
            }                                                                                      \
        }                                                                                          \
    } while (false)
#define IPC_LOG_TRACE(m, c, e) IPC_LOG_IMPL(::ipc::log::Level::Trace, m, c, std::nullopt, e)
#define IPC_LOG_DEBUG(m, c, e) IPC_LOG_IMPL(::ipc::log::Level::Debug, m, c, std::nullopt, e)
#define IPC_LOG_INFO(m, c, e) IPC_LOG_IMPL(::ipc::log::Level::Info, m, c, std::nullopt, e)
#define IPC_LOG_WARN(m, c, e) IPC_LOG_IMPL(::ipc::log::Level::Warn, m, c, std::nullopt, e)
#define IPC_LOG_ERROR(m, c, e) IPC_LOG_IMPL(::ipc::log::Level::Error, m, c, std::nullopt, e)
#define IPC_LOG_DEBUG_CTX(m, c, t, e) IPC_LOG_IMPL(::ipc::log::Level::Debug, m, c, t, e)
#define IPC_LOG_INFO_CTX(m, c, t, e) IPC_LOG_IMPL(::ipc::log::Level::Info, m, c, t, e)
#define IPC_LOG_WARN_CTX(m, c, t, e) IPC_LOG_IMPL(::ipc::log::Level::Warn, m, c, t, e)
#define IPC_LOG_ERROR_CTX(m, c, t, e) IPC_LOG_IMPL(::ipc::log::Level::Error, m, c, t, e)
