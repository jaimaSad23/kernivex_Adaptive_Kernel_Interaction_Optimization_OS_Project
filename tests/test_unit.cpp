// KERNIVEX - M01 unit tests (no Windows I/O; pure logic).
#include "test_framework.hpp"

#include "kernivex/core/cli.hpp"
#include "kernivex/core/json_writer.hpp"
#include "kernivex/core/text.hpp"
#include "kernivex/telemetry/capabilities.hpp"

#include <array>
#include <limits>
#include <string>
#include <vector>

using kernivex::core::CliErrorKind;
using kernivex::core::FlagSpec;
using kernivex::core::JsonWriter;
using kernivex::core::PlannedOption;
using kernivex::core::parse_flags;

namespace {

constexpr std::array<FlagSpec, 3> kFlags{{{"--help", "-h"}, {"--json", ""}, {"--verbose", ""}}};
constexpr std::array<PlannedOption, 1> kPlanned{{{"--mode", "M08"}}};

kernivex::core::CliParseResult parse(std::vector<std::string> arguments) {
    return parse_flags(arguments, kFlags, kPlanned);
}

}  // namespace

KX_TEST(unit_json_escape) {
    KX_CHECK(kernivex::core::json_escape("plain") == "plain");
    KX_CHECK(kernivex::core::json_escape("a\"b") == "a\\\"b");
    KX_CHECK(kernivex::core::json_escape("back\\slash") == "back\\\\slash");
    KX_CHECK(kernivex::core::json_escape("line\nbreak\ttab") == "line\\nbreak\\ttab");
    KX_CHECK(kernivex::core::json_escape(std::string("\x01", 1)) == "\\u0001");
    KX_CHECK(kernivex::core::json_escape(std::string("\x1f", 1)) == "\\u001f");
    // UTF-8 bytes above 0x7F are kept as they are (here: "é" = C3 A9).
    KX_CHECK(kernivex::core::json_escape("\xC3\xA9") == "\xC3\xA9");
}

KX_TEST(unit_json_writer_structure) {
    JsonWriter json;
    json.begin_object();
    json.key("a").int_value(-5);
    json.key("b").begin_array().bool_value(true).null_value().uint_value(7).end_array();
    json.key("c").begin_object().key("d").string_value("x").end_object();
    json.key("e").double_value(1.5);
    json.end_object();
    KX_CHECK_MSG(json.str() == R"({"a":-5,"b":[true,null,7],"c":{"d":"x"},"e":1.500})",
                 "unexpected JSON: " + json.str());
}

KX_TEST(unit_json_writer_nonfinite_is_null) {
    JsonWriter json;
    json.begin_array();
    json.double_value(std::numeric_limits<double>::infinity());
    json.double_value(std::numeric_limits<double>::quiet_NaN());
    json.end_array();
    KX_CHECK_MSG(json.str() == "[null,null]", "unexpected JSON: " + json.str());
}

KX_TEST(unit_cli_supported_flags) {
    const auto result = parse({"--json", "-h", "--verbose"});
    KX_CHECK(result.ok());
    KX_CHECK(result.has("--json"));
    KX_CHECK(result.has("--help"));  // alias -h is stored under its canonical name
    KX_CHECK(result.has("--verbose"));
    KX_CHECK(parse({}).ok());
}

KX_TEST(unit_cli_unknown_option_rejected) {
    const auto result = parse({"--json", "--bogus"});
    KX_CHECK(!result.ok());
    KX_CHECK(result.error == CliErrorKind::UnknownOption);
    KX_CHECK(result.message.find("--bogus") != std::string::npos);
}

KX_TEST(unit_cli_planned_option_rejected) {
    const auto spaced = parse({"--mode", "drab"});
    KX_CHECK(!spaced.ok());
    KX_CHECK(spaced.error == CliErrorKind::NotImplementedYet);
    KX_CHECK(spaced.message.find("M08") != std::string::npos);

    const auto joined = parse({"--mode=drab"});
    KX_CHECK(joined.error == CliErrorKind::NotImplementedYet);
}

KX_TEST(unit_cli_value_and_stray_word_rejected) {
    KX_CHECK(parse({"--json=1"}).error == CliErrorKind::UnexpectedValue);
    KX_CHECK(parse({"hello"}).error == CliErrorKind::UnexpectedValue);
    KX_CHECK(parse({""}).error == CliErrorKind::UnexpectedValue);
}

KX_TEST(unit_utf8_round_trip) {
    const std::wstring wide = L"KERNIVEX é中";
    const std::string utf8 = kernivex::core::to_utf8(wide);
    KX_CHECK(utf8 == "KERNIVEX \xC3\xA9\xE4\xB8\xAD");
    KX_CHECK(kernivex::core::to_wide(utf8) == wide);
    KX_CHECK(kernivex::core::to_utf8(L"").empty());
}

KX_TEST(unit_win32_error_text) {
    // ERROR_ACCESS_DENIED (5) always has a system message.
    const std::string text = kernivex::core::describe_win32_error(5);
    KX_CHECK_MSG(text.rfind("error 5 (", 0) == 0, "unexpected text: " + text);
    KX_CHECK(text.find("unknown error") == std::string::npos);
}

KX_TEST(unit_probe_status_names) {
    using kernivex::telemetry::ProbeStatus;
    KX_CHECK(kernivex::telemetry::to_string(ProbeStatus::Supported) == "supported");
    KX_CHECK(kernivex::telemetry::to_string(ProbeStatus::Unsupported) == "unsupported");
    KX_CHECK(kernivex::telemetry::to_string(ProbeStatus::Failed) == "failed");
}
