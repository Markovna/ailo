#include "Log.h"

#include <cstdio>
#include <iterator>
#include <string>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

namespace ailo::log {

class LogStream {
public:
    enum class Level {
        VERBOSE, INFO, DEBUG, WARNING, ERROR
    };

    explicit constexpr LogStream(Level level) : m_level(level) {}

    void emit(std::string_view fmt, std::format_args args);

private:
#if defined(__ANDROID__)
    static constexpr android_LogPriority androidPriority(Level level) {
        switch (level) {
            case Level::VERBOSE: return ANDROID_LOG_VERBOSE;
            case Level::INFO:    return ANDROID_LOG_INFO;
            case Level::DEBUG:   return ANDROID_LOG_DEBUG;
            case Level::WARNING: return ANDROID_LOG_WARN;
            case Level::ERROR:   return ANDROID_LOG_ERROR;
        }
        return ANDROID_LOG_INFO;
    }
#endif

    Level m_level;
};

static constinit LogStream cout(LogStream::Level::DEBUG);
static constinit LogStream cerr(LogStream::Level::ERROR);
static constinit LogStream cwarn(LogStream::Level::WARNING);
static constinit LogStream cinfo(LogStream::Level::INFO);
static constinit LogStream cverbose(LogStream::Level::VERBOSE);

Loggers const slog = {
    cout, cerr, cwarn, cinfo, cverbose
};

void write(LogStream& out, std::string_view fmt, std::format_args args) {
    out.emit(fmt, args);
}

void LogStream::emit(std::string_view fmt, std::format_args args) {
    thread_local std::string buffer;
    buffer.clear();
    std::vformat_to(std::back_inserter(buffer), fmt, args);

#if defined(__ANDROID__)
    __android_log_write(androidPriority(m_level), "ailo", buffer.c_str());
#else
    buffer.push_back('\n');
    FILE* const file = m_level == Level::ERROR ? stderr : stdout;
    fwrite(buffer.data(), 1, buffer.size(), file);
#endif

    if (buffer.capacity() > 1024) {
        buffer.resize(1024);
        buffer.shrink_to_fit();
    }
    buffer.clear();
}

}
