// =============================================================================
// @file        logger.hpp
// @brief       BodyOS logger system
// @author      Dennis Xie <xiezhaoli@roboct.com>
// @copyright   Copyright (c) 2026 Ascentiz / Roboct. All rights reserved.
//
// Functionality:
//   Provides a global singleton Logger, supporting TRACE/DEBUG/INFO/WARN/ERROR/FATAL levels.
//   Can output to both console (with colors) and file (rotating by size).
//   Thread-safe; optional asynchronous mode to avoid blocking the 1000Hz main loop with disk IO.
//
// Usage:
//   BODYOS_LOG_INFO("motor %d speed %.2f", id, speed);
//
// Initialization:
//   LogConfig cfg;
//   cfg.file_path = "/var/log/bodyos/bodyos.log";
//   Logger::instance().init(cfg);
// =============================================================================
#pragma once
#include <string>
#include <fstream>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <queue>
#include <atomic>
#include <cstdarg>
#include <sstream>

namespace bodyos {

enum class LogLevel : int {
    TRACE = 0, DEBUG = 1, INFO = 2, WARN = 3, ERROR = 4, FATAL = 5, OFF = 6,
};

const char* to_string(LogLevel lv);

struct LogConfig {
    bool        console       = true;    // Console output
    bool        colored       = true;    // Console coloring
    std::string file_path;               // File path, empty means console only
    LogLevel    level         = LogLevel::INFO;
    bool        async         = true;    // Asynchronous logging
    size_t      max_file_size = 10 * 1024 * 1024;   // Per-file rotation threshold; 0 disables in-process rotation (leave it to external logrotate)
    int         max_files     = 5;       // Number of historical files kept during in-process rotation
    size_t      queue_size    = 4096;    // Async queue limit
};

class Logger {
public:
    static Logger& instance();

    void init(const LogConfig& cfg);
    void shutdown();
    void set_level(LogLevel lv);
    LogLevel level() const { return level_.load(); }

    bool should_log(LogLevel lv) const {
        return lv >= level_.load() && level_.load() != LogLevel::OFF;
    }

    // printf style
    void log(LogLevel lv, const char* file, int line, const char* func,
             const char* fmt, ...) __attribute__((format(printf, 6, 7)));

    // Already formatted string
    void log_str(LogLevel lv, const char* file, int line, const char* func,
                 const std::string& msg);

    // Stream-style entry (used with BODYOS_LOG_STREAM macro)
    class Stream {
    public:
        Stream(Logger& lg, LogLevel lv, const char* file, int line, const char* func)
            : lg_(lg), lv_(lv), file_(file), line_(line), func_(func) {}
        ~Stream() {
            if (lg_.should_log(lv_))
                lg_.log_str(lv_, file_, line_, func_, oss_.str());
        }
        template <typename T>
        Stream& operator<<(const T& v) { oss_ << v; return *this; }
    private:
        Logger& lg_;
        LogLevel lv_;
        const char* file_;
        int line_;
        const char* func_;
        std::ostringstream oss_;
    };

private:
    Logger() = default;
    ~Logger();
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    void write_line(LogLevel lv, const std::string& line);
    void rotate_if_needed();
    void async_worker();

    std::atomic<LogLevel> level_{LogLevel::INFO};
    LogConfig             cfg_;
    std::ofstream         file_;
    size_t                written_bytes_ = 0;
    std::mutex            mtx_;

    std::thread              worker_;
    std::queue<std::string>  queue_;
    std::condition_variable  cv_;
    std::atomic<bool>        running_{false};
    std::atomic<uint64_t>    dropped_{0};
};

} // namespace bodyos

// =============================================================================
// Logging Macros
// =============================================================================
// Check the log level before evaluating arguments, so disabled levels (e.g. TRACE/DEBUG hex dumps in a 500Hz control loop)
// do not still build strings and slow down the hot send/receive path.
#define BODYOS_LOG_TRACE(...) \
    do { if (::bodyos::Logger::instance().should_log(::bodyos::LogLevel::TRACE)) \
        ::bodyos::Logger::instance().log(::bodyos::LogLevel::TRACE, \
            __FILE__, __LINE__, __func__, __VA_ARGS__); } while (0)

#define BODYOS_LOG_DEBUG(...) \
    do { if (::bodyos::Logger::instance().should_log(::bodyos::LogLevel::DEBUG)) \
        ::bodyos::Logger::instance().log(::bodyos::LogLevel::DEBUG, \
            __FILE__, __LINE__, __func__, __VA_ARGS__); } while (0)

#define BODYOS_LOG_INFO(...) \
    do { if (::bodyos::Logger::instance().should_log(::bodyos::LogLevel::INFO)) \
        ::bodyos::Logger::instance().log(::bodyos::LogLevel::INFO, \
            __FILE__, __LINE__, __func__, __VA_ARGS__); } while (0)

#define BODYOS_LOG_WARN(...) \
    do { if (::bodyos::Logger::instance().should_log(::bodyos::LogLevel::WARN)) \
        ::bodyos::Logger::instance().log(::bodyos::LogLevel::WARN, \
            __FILE__, __LINE__, __func__, __VA_ARGS__); } while (0)

#define BODYOS_LOG_ERROR(...) \
    do { if (::bodyos::Logger::instance().should_log(::bodyos::LogLevel::ERROR)) \
        ::bodyos::Logger::instance().log(::bodyos::LogLevel::ERROR, \
            __FILE__, __LINE__, __func__, __VA_ARGS__); } while (0)

#define BODYOS_LOG_FATAL(...) \
    do { if (::bodyos::Logger::instance().should_log(::bodyos::LogLevel::FATAL)) \
        ::bodyos::Logger::instance().log(::bodyos::LogLevel::FATAL, \
            __FILE__, __LINE__, __func__, __VA_ARGS__); } while (0)

#define BODYOS_LOG_STREAM(lv) \
    if (!::bodyos::Logger::instance().should_log(lv)) {} \
    else ::bodyos::Logger::Stream( \
        ::bodyos::Logger::instance(), lv, __FILE__, __LINE__, __func__)
