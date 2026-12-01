#include "Log.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif

namespace ipc::log {
namespace {
std::string quote(std::string_view text) {
    std::string out = "\"";
    constexpr char hex[] = "0123456789abcdef";
    for (std::size_t i = 0; i < text.size();) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += static_cast<char>(c);
            ++i;
        } else if (c < 32) {
            out += "\\u00";
            out += hex[c >> 4];
            out += hex[c & 15];
            ++i;
        } else if (c < 128) {
            out += static_cast<char>(c);
            ++i;
        } else {
            unsigned n = c >= 0xc2 && c <= 0xdf ? 2
                : c >= 0xe0 && c <= 0xef        ? 3
                : c >= 0xf0 && c <= 0xf4        ? 4
                                                : 0;
            bool valid = n && i + n <= text.size();
            for (unsigned j = 1; valid && j < n; ++j)
                valid = (static_cast<unsigned char>(text[i + j]) & 0xc0) == 0x80;
            if (valid && n == 3) {
                auto b = static_cast<unsigned char>(text[i + 1]);
                valid = !(c == 0xe0 && b < 0xa0) && !(c == 0xed && b >= 0xa0);
            }
            if (valid && n == 4) {
                auto b = static_cast<unsigned char>(text[i + 1]);
                valid = !(c == 0xf0 && b < 0x90) && !(c == 0xf4 && b >= 0x90);
            }
            if (valid) {
                out.append(text.substr(i, n));
                i += n;
            } else {
                out += "\\ufffd";
                ++i;
            }
        }
    }
    return out + '"';
}
std::string timestamp(std::chrono::system_clock::time_point time) {
    auto seconds = std::chrono::system_clock::to_time_t(time);
    std::tm utc{};
    gmtime_r(&seconds, &utc);
    auto millis =
        std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count() %
        1000;
    std::ostringstream out;
    out << std::put_time(&utc, "%Y-%m-%dT%H:%M:%S") << '.' << std::setfill('0') << std::setw(3)
        << millis << 'Z';
    return out.str();
}
std::string threadId() {
#ifdef __linux__
    return std::to_string(::syscall(SYS_gettid));
#else
    std::ostringstream out;
    out << std::this_thread::get_id();
    return out.str();
#endif
}
std::string safeService(std::string text) {
    if (text.empty())
        text = "process";
    text.resize(std::min<std::size_t>(text.size(), 80));
    for (auto& c : text)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '-' || c == '.'))
            c = '_';
    return text;
}
} // namespace
const char* name(Level level) noexcept {
    switch (level) {
    case Level::Trace:
        return "TRACE";
    case Level::Debug:
        return "DEBUG";
    case Level::Info:
        return "INFO";
    case Level::Warn:
        return "WARN";
    case Level::Error:
        return "ERROR";
    default:
        return "OFF";
    }
}
Level parseLevel(std::string_view value) {
    for (auto level :
         {Level::Trace, Level::Debug, Level::Info, Level::Warn, Level::Error, Level::Off})
        if (value == name(level))
            return level;
    throw std::invalid_argument("IPC_LOG_LEVEL must be TRACE/DEBUG/INFO/WARN/ERROR/OFF");
}
Logger::Logger() noexcept {
    if (const char* level = std::getenv("IPC_LOG_LEVEL")) {
        try {
            level_ = parseLevel(level);
        } catch (...) {
        }
    }
}
Logger& Logger::instance() {
    static Logger logger;
    return logger;
}
Logger::~Logger() {
    shutdown();
}
void Logger::startLocked(Config config) {
    if (const char* dir = std::getenv("IPC_LOG_DIR"))
        config.directory = dir;
    if (const char* level = std::getenv("IPC_LOG_LEVEL"))
        config.level = parseLevel(level);
    if (const char* console = std::getenv("IPC_LOG_CONSOLE"))
        config.console = std::string_view(console) == "1";
    if (!config.queueCapacity || config.maxFileBytes < 256 || !config.backups ||
        config.backups > 100 || !config.maxMessageBytes || config.maxMessageBytes > 16384)
        throw std::invalid_argument("invalid logger limits");
    config.service = safeService(std::move(config.service));
    if (config.level == Level::Off) {
        config_ = std::move(config);
        level_ = Level::Off;
        started_ = true;
        return;
    }
    std::filesystem::create_directories(config.directory);
    const auto run = std::chrono::duration_cast<std::chrono::microseconds>(
                         std::chrono::system_clock::now().time_since_epoch())
                         .count();
    static std::atomic<std::uint64_t> runs{0};
    path_ = (std::filesystem::path(config.directory) /
             (config.service + "-" + std::to_string(::getpid()) + "-" + std::to_string(run) + "-" +
              std::to_string(runs.fetch_add(1)) + ".jsonl"))
                .string();
    file_.open(path_, std::ios::out | std::ios::app | std::ios::binary);
    if (!file_)
        throw std::runtime_error("cannot open log file: " + path_);
    config_ = std::move(config);
    level_ = config_.level;
    started_ = true;
    try {
        writer_ = std::thread([this] { this->run(); });
    } catch (...) {
        started_ = false;
        file_.close();
        throw;
    }
}
void Logger::configure(Config config) {
    std::lock_guard<std::mutex> lifecycle(lifecycle_);
    std::lock_guard<std::mutex> lock(mutex_);
    if (started_ || terminal_ || failed_)
        throw std::logic_error("configure logger before first log");
    startLocked(std::move(config));
}
bool Logger::enabled(Level level) const noexcept {
    return level != Level::Off && level >= level_.load() && !terminal_ && !failed_;
}
void Logger::write(Level level,
                   std::string_view module,
                   std::string_view component,
                   const char* function,
                   const char* source,
                   int line,
                   std::string message,
                   std::optional<Trace> trace,
                   std::string_view service) noexcept {
    if (!enabled(level))
        return;
    try {
        const auto now = std::chrono::system_clock::now();
        const auto tid = threadId();
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_ || terminal_ || failed_)
            return;
        if (!started_)
            startLocked(Config{});
        if (level < level_.load())
            return;
        if (queue_.size() >= config_.queueCapacity) {
            ++dropped_;
            ready_.notify_one();
            return;
        }
        if (message.size() > config_.maxMessageBytes) {
            message.resize(config_.maxMessageBytes);
            message += " [truncated]";
        }
        queue_.push_back({level,
                          std::string(module.substr(0, 80)),
                          std::string(component.substr(0, 120)),
                          std::string(function).substr(0, 160),
                          std::string(source).substr(0, 256),
                          std::move(message),
                          tid,
                          service.empty() ? config_.service : std::string(service.substr(0, 120)),
                          line,
                          trace,
                          now,
                          next_ + 1});
        ++next_;
        ready_.notify_one();
    } catch (...) {
        std::lock_guard<std::mutex> lock(mutex_);
        failed_ = true;
        if (errors_.fetch_add(1) == 0)
            std::fputs("IPC logger: cannot enqueue/open log file\n", stderr);
        drained_.notify_all();
    }
}
std::string Logger::encode(const Record& r) const {
    const auto us =
        std::chrono::duration_cast<std::chrono::microseconds>(r.time.time_since_epoch()).count();
    std::ostringstream out;
    out << "{\"timestamp\":" << quote(timestamp(r.time)) << ",\"time_us\":" << us
        << ",\"level\":" << quote(name(r.level)) << ",\"service\":" << quote(r.service)
        << ",\"module\":" << quote(r.module) << ",\"component\":" << quote(r.component)
        << ",\"class\":" << quote(r.component) << ",\"function\":" << quote(r.function)
        << ",\"file\":" << quote(r.file) << ",\"line\":" << r.line << ",\"pid\":" << ::getpid()
        << ",\"tid\":" << quote(r.tid) << ",\"seq\":" << r.sequence
        << ",\"message\":" << quote(r.message);
    if (r.trace) {
        const auto& t = *r.trace;
        out << ",\"caller\":\"" << t.caller << "\",\"request\":\"" << t.request
            << "\",\"source\":\"" << t.source << "\",\"destination\":\"" << t.destination
            << "\",\"service_id\":\"" << t.service << "\",\"operation\":\"" << t.operation << '"';
    }
    out << "}\n";
    return out.str();
}
void Logger::rotate() {
    file_.close();
    std::error_code ec;
    std::filesystem::remove(path_ + '.' + std::to_string(config_.backups), ec);
    for (unsigned n = config_.backups; n > 1; --n) {
        auto from = path_ + '.' + std::to_string(n - 1);
        if (std::filesystem::exists(from))
            std::filesystem::rename(from, path_ + '.' + std::to_string(n));
    }
    std::filesystem::rename(path_, path_ + ".1");
    file_.open(path_, std::ios::out | std::ios::app | std::ios::binary);
    if (!file_)
        throw std::runtime_error("cannot rotate log file");
    fileBytes_ = 0;
}
void Logger::output(const Record& record) {
    auto line = encode(record);
    if (fileBytes_ && fileBytes_ + line.size() > config_.maxFileBytes)
        rotate();
    file_.write(line.data(), static_cast<std::streamsize>(line.size()));
    if (!file_)
        throw std::runtime_error("cannot write log file");
    fileBytes_ += line.size();
    ++written_;
    if (config_.console)
        std::cerr << timestamp(record.time) << " [" << name(record.level) << "] " << record.service
                  << '/' << record.module << ' ' << record.component << ' ' << record.function
                  << ':' << record.line << ' ' << record.message << '\n';
}
void Logger::run() noexcept {
    std::uint64_t reported = 0;
    try {
        for (;;) {
            std::deque<Record> batch;
            bool stopping;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                ready_.wait_for(lock, std::chrono::milliseconds(200), [this] {
                    return stopping_ || !queue_.empty();
                });
                batch.swap(queue_);
                stopping = stopping_;
            }
            // External clear truncates in place. Refresh rotation accounting after flushing.
            file_.flush();
            if (!file_)
                throw std::runtime_error("cannot flush log file");
            fileBytes_ = std::filesystem::file_size(path_);
            std::uint64_t completed = 0;
            for (const auto& record : batch) {
                output(record);
                completed = record.sequence;
            }
            const auto dropped = dropped_.load();
            if (dropped > reported) {
                output(
                    {Level::Warn,
                     "SocketTest",
                     "Logger",
                     "run",
                     __FILE__,
                     "Queue overflow: dropped " + std::to_string(dropped - reported) + " records",
                     threadId(),
                     config_.service,
                     __LINE__,
                     {},
                     std::chrono::system_clock::now(),
                     0});
                reported = dropped;
            }
            file_.flush();
            if (!file_)
                throw std::runtime_error("cannot flush log file");
            {
                std::lock_guard<std::mutex> lock(mutex_);
                completed_ = std::max(completed_, completed);
                drained_.notify_all();
                if (stopping && queue_.empty())
                    break;
            }
        }
    } catch (...) {
        std::lock_guard<std::mutex> lock(mutex_);
        ++errors_;
        failed_ = true;
        std::fputs("IPC logger: file writer failed; logging disabled\n", stderr);
        drained_.notify_all();
    }
}
bool Logger::flush() {
    std::unique_lock<std::mutex> lock(mutex_);
    const auto target = next_;
    drained_.wait(lock, [&] { return completed_ >= target || failed_; });
    return !failed_;
}
void Logger::shutdown() noexcept {
    std::lock_guard<std::mutex> lifecycle(lifecycle_);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        terminal_ = true;
        stopping_ = true;
        ready_.notify_all();
    }
    if (writer_.joinable())
        writer_.join();
    file_.close();
}
Stats Logger::stats() const noexcept {
    return {written_.load(), dropped_.load(), errors_.load()};
}
std::string Logger::path() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return path_;
}
} // namespace ipc::log
