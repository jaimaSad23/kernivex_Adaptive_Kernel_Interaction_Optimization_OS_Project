// KERNIVEX - logging implementation (M02).
#include "kernivex/core/log.hpp"

#include "kernivex/core/clock.hpp"

#include <atomic>
#include <cstdio>
#include <mutex>
#include <optional>
#include <utility>

namespace kernivex::core {

namespace {

std::atomic<int> g_level{static_cast<int>(LogLevel::Warning)};

std::mutex& log_mutex() {
    static std::mutex mutex;
    return mutex;
}

LogSink& log_sink() {
    static LogSink sink;
    return sink;
}

QpcTicks process_start_ticks() {
    static const QpcTicks start = QpcClock::now();
    return start;
}

// Appends `text`, replacing control characters with spaces, and stops after
// `limit` bytes without splitting a UTF-8 multi-byte character.
void append_sanitized(std::string& out, std::string_view text, std::size_t limit, bool& truncated) {
    truncated = false;
    std::size_t length = text.size();
    if (length > limit) {
        length = limit;
        // Back up to the start of a UTF-8 character (continuation bytes are 10xxxxxx).
        while (length > 0 && (static_cast<unsigned char>(text[length]) & 0xC0u) == 0x80u) {
            --length;
        }
        truncated = true;
    }
    for (std::size_t index = 0; index < length; ++index) {
        const auto byte = static_cast<unsigned char>(text[index]);
        out += (byte < 0x20u || byte == 0x7Fu) ? ' ' : static_cast<char>(byte);
    }
}

}  // namespace

void set_log_level(LogLevel level) noexcept { g_level.store(static_cast<int>(level), std::memory_order_relaxed); }

LogLevel log_level() noexcept { return static_cast<LogLevel>(g_level.load(std::memory_order_relaxed)); }

bool log_enabled(LogLevel level) noexcept {
    return level != LogLevel::Off && static_cast<int>(level) >= g_level.load(std::memory_order_relaxed);
}

const char* to_string(LogLevel level) noexcept {
    switch (level) {
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info: return "INFO ";
        case LogLevel::Warning: return "WARN ";
        case LogLevel::Error: return "ERROR";
        case LogLevel::Off: return "OFF  ";
    }
    return "?    ";
}

void set_log_sink(LogSink sink) {
    std::lock_guard<std::mutex> lock(log_mutex());
    log_sink() = std::move(sink);
}

std::string format_log_line(LogLevel level, std::string_view component, std::string_view message,
                            double seconds_since_start) {
    char prefix[48];
    std::snprintf(prefix, sizeof(prefix), "[kernivex +%.3fs] %s ", seconds_since_start, to_string(level));
    std::string line = prefix;
    bool truncated = false;
    append_sanitized(line, component.empty() ? std::string_view("general") : component, 64, truncated);
    line += ": ";
    append_sanitized(line, message, kMaxLogMessageBytes, truncated);
    if (truncated) {
        line += "...[truncated]";
    }
    line += '\n';
    return line;
}

void log_message(LogLevel level, std::string_view component, std::string_view message) {
    if (!log_enabled(level)) {
        return;
    }
    const QpcTicks start = process_start_ticks();
    const std::optional<std::int64_t> elapsed = elapsed_ticks(start, QpcClock::now());
    const std::optional<std::int64_t> micros =
        elapsed ? ticks_to(TimeUnit::Microseconds, *elapsed, QpcClock::frequency()) : std::nullopt;
    const double seconds = micros ? static_cast<double>(*micros) / 1.0e6 : 0.0;
    const std::string line = format_log_line(level, component, message, seconds);

    std::lock_guard<std::mutex> lock(log_mutex());
    if (log_sink()) {
        log_sink()(line);
        return;
    }
    std::fwrite(line.data(), 1, line.size(), stderr);
    std::fflush(stderr);
}

}  // namespace kernivex::core
