// KERNIVEX - M02 tests: JSON writer state validation and logging.
#include "test_framework.hpp"

#include "kernivex/core/json_writer.hpp"
#include "kernivex/core/log.hpp"

#include <clocale>
#include <cstdio>
#include <cstdint>
#include <limits>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using kernivex::core::JsonWriter;
using kernivex::core::LogLevel;

// ---------------------------------------------------------------------------
// JSON writer
// ---------------------------------------------------------------------------
KX_TEST(unit_json_invalid_state_transitions) {
    {
        JsonWriter json;
        json.key("x");
        KX_CHECK(!json.ok() && json.error().find("outside an object") != std::string::npos);
        KX_CHECK(json.str().empty() && !json.complete());
    }
    {
        JsonWriter json;
        json.begin_object().int_value(1);  // value without key
        KX_CHECK(!json.ok() && json.str() == "{");
    }
    {
        JsonWriter json;
        json.begin_object().key("a").key("b");
        KX_CHECK(!json.ok() && json.error().find("twice") != std::string::npos);
    }
    {
        JsonWriter json;
        json.begin_object().end_array();
        KX_CHECK(!json.ok() && json.error().find("end_array") != std::string::npos);
    }
    {
        JsonWriter json;
        json.begin_object().key("a").end_object();
        KX_CHECK(!json.ok() && json.error().find("without a value") != std::string::npos);
    }
    {
        JsonWriter json;
        json.int_value(1).int_value(2);  // two top-level values
        KX_CHECK(!json.ok() && json.str() == "1");
    }
    {
        JsonWriter json;
        json.end_object();  // nothing open
        KX_CHECK(!json.ok());
    }
    {
        // After the first error, everything else is ignored and the first
        // message is kept.
        JsonWriter json;
        json.begin_array().end_object();
        const std::string first_error = json.error();
        const std::string output = json.str();
        json.string_value("ignored").end_array().begin_object();
        KX_CHECK(json.error() == first_error && json.str() == output && !json.complete());
    }
}

KX_TEST(unit_json_completion_validation) {
    JsonWriter empty;
    KX_CHECK(empty.ok() && !empty.complete());

    JsonWriter open;
    open.begin_object();
    KX_CHECK(open.ok() && !open.complete() && open.depth() == 1);

    JsonWriter closed;
    closed.begin_object().end_object();
    KX_CHECK(closed.complete() && closed.str() == "{}");

    JsonWriter scalar;
    scalar.string_value("x");
    KX_CHECK(scalar.complete() && scalar.str() == "\"x\"");

    JsonWriter report;  // shaped like kernivex.capabilities.v1
    report.begin_object();
    report.key("schema").string_value("kernivex.capabilities.v1");
    report.key("summary").begin_object().key("core_total").uint_value(11).key("core_all_supported").bool_value(true).end_object();
    report.key("probes").begin_array().begin_object().key("id").string_value("qpc").key("facts").begin_object().end_object().end_object().end_array();
    report.key("not_probed_in_m01").begin_array().string_value("etw_tracing").end_array();
    report.end_object();
    KX_CHECK_MSG(report.complete(), report.error());
    KX_CHECK(report.str() ==
             R"({"schema":"kernivex.capabilities.v1","summary":{"core_total":11,"core_all_supported":true},)"
             R"("probes":[{"id":"qpc","facts":{}}],"not_probed_in_m01":["etw_tracing"]})");
}

KX_TEST(unit_json_numbers_nesting_and_escaping) {
    JsonWriter json;
    json.begin_array();
    json.int_value(std::numeric_limits<std::int64_t>::min());
    json.int_value(std::numeric_limits<std::int64_t>::max());
    json.uint_value(std::numeric_limits<std::uint64_t>::max());
    json.double_value(1.5).double_value(-0.25).double_value(1.0e15).double_value(0.0004);
    json.double_value(std::numeric_limits<double>::quiet_NaN());
    json.end_array();
    KX_CHECK_MSG(json.str() == "[-9223372036854775808,9223372036854775807,18446744073709551615,"
                               "1.500,-0.250,1000000000000000.000,0.000,null]",
                 json.str());

    // Locale independence: even if a locale with a decimal comma is active,
    // std::to_chars still writes '.'.
    const char* previous = std::setlocale(LC_NUMERIC, nullptr);
    const std::string saved = previous != nullptr ? previous : "C";
    const char* german = std::setlocale(LC_NUMERIC, "de-DE");
    if (german == nullptr) {
        german = std::setlocale(LC_NUMERIC, "German_Germany.1252");
    }
    JsonWriter localized;
    localized.double_value(2.75);
    std::setlocale(LC_NUMERIC, saved.c_str());
    std::printf("  decimal-comma locale available: %s\n", german != nullptr ? "yes" : "no (checked in C locale)");
    KX_CHECK_MSG(localized.str() == "2.750", localized.str());

    // Deep nesting and escaped keys.
    JsonWriter deep;
    for (int level = 0; level < 50; ++level) {
        deep.begin_array();
    }
    for (int level = 0; level < 50; ++level) {
        deep.end_array();
    }
    KX_CHECK(deep.complete() && deep.str().size() == 100);
    JsonWriter keys;
    keys.begin_object().key("quote\"line\n").string_value("tab\t").end_object();
    KX_CHECK(keys.complete() && keys.str() == R"({"quote\"line\n":"tab\t"})");
}

// ---------------------------------------------------------------------------
// Logging
// ---------------------------------------------------------------------------
namespace {

// Restores the global log configuration when a test ends.
struct LogStateGuard {
    LogLevel saved = kernivex::core::log_level();
    ~LogStateGuard() {
        kernivex::core::set_log_sink({});
        kernivex::core::set_log_level(saved);
    }
};

}  // namespace

KX_TEST(unit_log_format_and_sanitize) {
    using kernivex::core::format_log_line;
    KX_CHECK(format_log_line(LogLevel::Warning, "comp", "a\nb\rc", 1.5) == "[kernivex +1.500s] WARN  comp: a b c\n");
    KX_CHECK(format_log_line(LogLevel::Error, "", "x", 0.0) == "[kernivex +0.000s] ERROR general: x\n");

    const std::string long_message(2000, 'x');
    const std::string line = format_log_line(LogLevel::Info, "c", long_message, 0.0);
    KX_CHECK(line.find("...[truncated]\n") != std::string::npos);
    KX_CHECK(line.find(std::string(kernivex::core::kMaxLogMessageBytes, 'x')) != std::string::npos);
    KX_CHECK(line.find(std::string(kernivex::core::kMaxLogMessageBytes + 1, 'x')) == std::string::npos);

    // Truncation never splits a UTF-8 character: 1023 'a' + "é" (2 bytes) is
    // cut before the "é", not in the middle of it.
    const std::string utf8_message = std::string(1023, 'a') + "\xC3\xA9" + "tail";
    const std::string utf8_line = format_log_line(LogLevel::Info, "c", utf8_message, 0.0);
    KX_CHECK(utf8_line.find("\xC3") == std::string::npos);
    KX_CHECK(utf8_line.find(std::string(1023, 'a') + "...[truncated]") != std::string::npos);
}

KX_TEST(unit_log_level_filtering_and_sink) {
    LogStateGuard guard;
    std::vector<std::string> lines;
    kernivex::core::set_log_sink([&lines](std::string_view line) { lines.emplace_back(line); });

    kernivex::core::set_log_level(LogLevel::Info);
    KX_CHECK(!kernivex::core::log_enabled(LogLevel::Debug) && kernivex::core::log_enabled(LogLevel::Info));
    kernivex::core::log_debug("test", "hidden");
    kernivex::core::log_info("test", "visible info");
    kernivex::core::log_error("test", "visible error");
    KX_CHECK(lines.size() == 2);
    KX_CHECK(lines[0].find("INFO  test: visible info\n") != std::string::npos);
    KX_CHECK(lines[1].find("ERROR test: visible error\n") != std::string::npos);

    kernivex::core::set_log_level(LogLevel::Off);
    kernivex::core::log_error("test", "suppressed");
    KX_CHECK(lines.size() == 2);
    KX_CHECK(!kernivex::core::log_enabled(LogLevel::Off));
}

KX_TEST(unit_log_thread_safety) {
    LogStateGuard guard;
    std::vector<std::string> lines;  // the sink runs under the logger's mutex
    kernivex::core::set_log_sink([&lines](std::string_view line) { lines.emplace_back(line); });
    kernivex::core::set_log_level(LogLevel::Debug);

    constexpr int kThreads = 4;
    constexpr int kPerThread = 250;
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([t] {
            for (int i = 0; i < kPerThread; ++i) {
                kernivex::core::log_debug("thread" + std::to_string(t), "message " + std::to_string(i));
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    KX_CHECK(lines.size() == static_cast<std::size_t>(kThreads * kPerThread));
    for (const std::string& line : lines) {
        KX_CHECK(line.rfind("[kernivex +", 0) == 0);  // every line is whole
        KX_CHECK(line.find('\n') == line.size() - 1);  // exactly one line break, at the end
    }
}
