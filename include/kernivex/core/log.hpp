// KERNIVEX - lightweight diagnostic logging (M02).
//
// Logging policy
// --------------
//  * Diagnostics go to STDERR only. stdout is reserved for machine-readable
//    output (for example exactly one JSON document with --json).
//  * One line per message: "[kernivex +12.345s] WARN  component: text".
//    Line breaks and other control characters inside a message are replaced
//    by spaces, so a message can never forge extra log lines.
//  * Messages longer than kMaxLogMessageBytes are truncated (on a UTF-8
//    character boundary) and marked "...[truncated]".
//  * Nothing is accumulated in memory: each line is written and flushed
//    immediately. There is no log file.
//  * Thread-safe: a mutex makes each line atomic with respect to other log
//    lines; the level is an atomic value.
//  * Do not log personal information: no user names, computer names, profile
//    paths, credentials or message payload contents. Log ids, counts, error
//    codes and operation names instead.
//  * Default level: Warning. Levels below the current level cost one atomic
//    load and are not formatted.
//
// Tests (and future tools) may install a sink that receives each finished
// line instead of stderr; the sink is called with the mutex held and must not
// log itself.
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>

namespace kernivex::core {

enum class LogLevel { Debug = 0, Info = 1, Warning = 2, Error = 3, Off = 4 };

inline constexpr std::size_t kMaxLogMessageBytes = 1024;

void set_log_level(LogLevel level) noexcept;
[[nodiscard]] LogLevel log_level() noexcept;
[[nodiscard]] bool log_enabled(LogLevel level) noexcept;

[[nodiscard]] const char* to_string(LogLevel level) noexcept;

// Installs a sink receiving each complete line (including the final '\n').
// Pass an empty function to restore stderr output.
using LogSink = std::function<void(std::string_view line)>;
void set_log_sink(LogSink sink);

// Formats one line exactly as it would be written (exposed for tests).
[[nodiscard]] std::string format_log_line(LogLevel level, std::string_view component,
                                          std::string_view message, double seconds_since_start);

void log_message(LogLevel level, std::string_view component, std::string_view message);

inline void log_debug(std::string_view component, std::string_view message) {
    log_message(LogLevel::Debug, component, message);
}
inline void log_info(std::string_view component, std::string_view message) {
    log_message(LogLevel::Info, component, message);
}
inline void log_warning(std::string_view component, std::string_view message) {
    log_message(LogLevel::Warning, component, message);
}
inline void log_error(std::string_view component, std::string_view message) {
    log_message(LogLevel::Error, component, message);
}

}  // namespace kernivex::core
