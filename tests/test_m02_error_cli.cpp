// KERNIVEX - M02 tests: structured errors and the extended CLI parser.
#include "test_framework.hpp"

#include "kernivex/core/cli.hpp"
#include "kernivex/core/error.hpp"
#include "kernivex/core/exit_codes.hpp"
#include "kernivex/core/platform.hpp"
#include "kernivex/core/socket.hpp"

#include <array>
#include <string>
#include <vector>

using kernivex::core::CliErrorKind;
using kernivex::core::Error;
using kernivex::core::ErrorDomain;
using kernivex::core::OptionKind;
using kernivex::core::OptionSpec;

namespace {

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

}  // namespace

// ---------------------------------------------------------------------------
// Errors
// ---------------------------------------------------------------------------
KX_TEST(unit_error_win32_and_winsock) {
    const Error win32 = Error::win32("CreateEventW", ERROR_ACCESS_DENIED);
    KX_CHECK(win32.is_error() && win32.domain() == ErrorDomain::Win32);
    KX_CHECK(win32.code() == 5);
    KX_CHECK(win32.operation() == "CreateEventW");
    KX_CHECK_MSG(contains(win32.to_string(), "CreateEventW failed: Win32 error 5 ("), win32.to_string());
    KX_CHECK(!contains(win32.message(), "unknown error"));

    const Error socket_error = Error::winsock("connect", WSAECONNREFUSED);
    KX_CHECK(socket_error.domain() == ErrorDomain::Winsock && socket_error.code() == 10061);
    KX_CHECK_MSG(contains(socket_error.to_string(), "connect failed: Winsock error 10061 ("), socket_error.to_string());

    const Error none;
    KX_CHECK(!none.is_error() && none.to_string() == "no error");

    Error with_context = Error::win32("CreateNamedPipeW", ERROR_PIPE_BUSY);
    with_context.with_detail("while creating the control pipe");
    KX_CHECK(with_context.code() == ERROR_PIPE_BUSY);  // context never changes the code
    KX_CHECK(contains(with_context.to_string(), "while creating the control pipe"));
}

KX_TEST(unit_error_hresult_kept_separate) {
    const long access_denied_hr = static_cast<long>(0x80070005UL);  // E_ACCESSDENIED
    const Error hr = Error::hresult("CreateIoRing", access_denied_hr);
    KX_CHECK(hr.domain() == ErrorDomain::HResult);
    KX_CHECK(hr.hresult_value() == access_denied_hr);
    KX_CHECK(hr.code() == 0);  // not stored as a Win32 code
    KX_CHECK_MSG(contains(hr.to_string(), "CreateIoRing failed: HRESULT 0x80070005"), hr.to_string());
    KX_CHECK(!contains(hr.to_string(), "Win32 error"));
    KX_CHECK(kernivex::core::format_hresult(static_cast<long>(0x80004005UL)) == "0x80004005");
    KX_CHECK(std::string(kernivex::core::to_string(ErrorDomain::HResult)) == "hresult");
}

KX_TEST(os_error_last_error_captured_immediately) {
    const std::wstring missing = L"Local\\kernivex-m02-does-not-exist-" + std::to_wstring(::GetCurrentProcessId());
    HANDLE opened = ::OpenEventW(SYNCHRONIZE, FALSE, missing.c_str());
    const Error error = Error::last_win32("OpenEventW");  // captured first
    KX_CHECK(opened == nullptr);
    ::SetLastError(ERROR_INVALID_PARAMETER);  // later calls cannot change the captured code
    KX_CHECK_MSG(error.code() == ERROR_FILE_NOT_FOUND, "captured " + std::to_string(error.code()));

    kernivex::core::WinsockSession session;
    KX_CHECK(session.ok());
    KX_CHECK(::closesocket(INVALID_SOCKET) == SOCKET_ERROR);
    const Error socket_error = Error::last_winsock("closesocket");
    ::WSASetLastError(0);
    KX_CHECK_MSG(socket_error.code() == WSAENOTSOCK, "captured " + std::to_string(socket_error.code()));
}

KX_TEST(unit_error_exit_codes_and_result) {
    using namespace kernivex;
    KX_CHECK(core::Error::win32("x", 5).exit_code() == exit_code::kRuntimeError);
    const core::Error usage = core::Error::kernivex("parse", "unknown option", exit_code::kUsageError);
    KX_CHECK(usage.exit_code() == exit_code::kUsageError && usage.message() == "unknown option");
    KX_CHECK(core::Error::kernivex("verify", "sequence gap", exit_code::kIntegrityFailure).exit_code() == 3);

    const core::Result<int> good = 42;
    KX_CHECK(good.ok() && good.value() == 42);
    const core::Result<int> bad = core::Error::win32("ReadFile", ERROR_HANDLE_EOF);
    KX_CHECK(!bad.ok() && bad.error().code() == ERROR_HANDLE_EOF);
    const core::Result<void> done;
    KX_CHECK(done.ok());
    const core::Result<void> failed = core::Error::winsock("send", WSAECONNRESET);
    KX_CHECK(!failed.ok() && failed.error().domain() == core::ErrorDomain::Winsock);
}

// ---------------------------------------------------------------------------
// CLI parser
// ---------------------------------------------------------------------------
namespace {

const std::array<OptionSpec, 6> kOptions{{
    {"--input", "", OptionKind::String},
    {"--generate-lines", "", OptionKind::Integer, 1, 5'000'000},
    {"--messages", "-m", OptionKind::Integer, 1, 10'000'000},
    {"--offset", "", OptionKind::Integer, -10, 10},
    {"--any", "", OptionKind::Integer},
    {"--json", "", OptionKind::Flag},
}};
const std::array<kernivex::core::PlannedOption, 1> kPlannedOptions{{{"--mode", "M08"}}};
const std::array<kernivex::core::OptionConflict, 1> kConflicts{{{"--input", "--generate-lines"}}};

kernivex::core::CliParseResult parse(std::vector<std::string> arguments) {
    return kernivex::core::parse_command_line(arguments, kOptions, kPlannedOptions, kConflicts);
}

}  // namespace

KX_TEST(unit_cli_string_and_integer_values) {
    const auto result = parse({"--input", "logs.txt", "--messages=500", "--json"});
    KX_CHECK_MSG(result.ok(), result.message);
    KX_CHECK(result.string_value("--input") == std::string("logs.txt"));
    KX_CHECK(result.integer_value("--messages") == 500);
    KX_CHECK(result.has("--json") && result.has("--input") && result.has("--messages"));
    KX_CHECK(!result.has("--offset") && !result.integer_value("--offset").has_value());

    const auto alias = parse({"-m", "7"});
    KX_CHECK(alias.ok() && alias.integer_value("--messages") == 7);  // stored under the canonical name

    const auto negative = parse({"--offset", "-5"});  // "-5" is accepted as a value
    KX_CHECK_MSG(negative.ok(), negative.message);
    KX_CHECK(negative.integer_value("--offset") == -5);

    const auto with_equals_dash = parse({"--input=-strange-name"});
    KX_CHECK(with_equals_dash.ok() && with_equals_dash.string_value("--input") == std::string("-strange-name"));
}

KX_TEST(unit_cli_integer_bounds_and_overflow) {
    KX_CHECK(parse({"--messages", "1"}).ok());
    KX_CHECK(parse({"--messages", "10000000"}).ok());
    KX_CHECK(parse({"--messages", "0"}).error == CliErrorKind::OutOfRange);
    KX_CHECK(parse({"--messages", "10000001"}).error == CliErrorKind::OutOfRange);
    KX_CHECK(parse({"--offset", "-11"}).error == CliErrorKind::OutOfRange);
    KX_CHECK(parse({"--any", "9223372036854775807"}).integer_value("--any") == 9'223'372'036'854'775'807LL);
    KX_CHECK(parse({"--any", "-9223372036854775808"}).ok());
    KX_CHECK(parse({"--any", "9223372036854775808"}).error == CliErrorKind::IntegerOverflow);
    KX_CHECK(parse({"--any", "-9223372036854775809"}).error == CliErrorKind::IntegerOverflow);
    KX_CHECK(parse({"--messages", "99999999999999999999"}).error == CliErrorKind::IntegerOverflow);
    const auto range = parse({"--messages", "0"});
    KX_CHECK_MSG(contains(range.message, "outside the allowed range 1..10000000"), range.message);
}

KX_TEST(unit_cli_missing_and_invalid_values) {
    KX_CHECK(parse({"--messages"}).error == CliErrorKind::MissingValue);
    KX_CHECK(parse({"--messages", "--json"}).error == CliErrorKind::MissingValue);
    KX_CHECK(parse({"--input="}).error == CliErrorKind::MissingValue);
    KX_CHECK(parse({"--input", "-"}).error == CliErrorKind::MissingValue);  // "-" is not a number
    for (const char* bad : {"abc", "1.5", "+5", " 5", "5 ", "0x10", "5x", "--", "-"}) {
        const auto result = parse({std::string("--messages=") + bad});
        KX_CHECK_MSG(result.error == CliErrorKind::InvalidNumber,
                     std::string("'") + bad + "' gave " + kernivex::core::to_string(result.error));
    }
    std::int64_t value = 0;
    KX_CHECK(kernivex::core::parse_decimal_int64("-42", value) == kernivex::core::IntegerParseStatus::Ok && value == -42);
    KX_CHECK(kernivex::core::parse_decimal_int64("", value) == kernivex::core::IntegerParseStatus::Invalid);
    KX_CHECK(kernivex::core::parse_decimal_int64("007", value) == kernivex::core::IntegerParseStatus::Ok && value == 7);
}

KX_TEST(unit_cli_duplicate_conflict_and_positional) {
    KX_CHECK(parse({"--json", "--json"}).error == CliErrorKind::DuplicateOption);
    KX_CHECK(parse({"--messages", "1", "-m", "2"}).error == CliErrorKind::DuplicateOption);
    const auto duplicate = parse({"--input", "a", "--input", "b"});
    KX_CHECK_MSG(contains(duplicate.message, "was given more than once"), duplicate.message);
    KX_CHECK(parse({"--input", "a", "--generate-lines", "10"}).error == CliErrorKind::ConflictingOptions);
    KX_CHECK(parse({"--generate-lines", "10"}).ok());
    KX_CHECK(parse({"file.txt"}).error == CliErrorKind::UnexpectedValue);
    KX_CHECK(parse({"--bogus"}).error == CliErrorKind::UnknownOption);
    KX_CHECK(parse({"--mode", "drab"}).error == CliErrorKind::NotImplementedYet);
    KX_CHECK(parse({"--json=yes"}).error == CliErrorKind::UnexpectedValue);
    KX_CHECK(std::string(kernivex::core::to_string(CliErrorKind::ConflictingOptions)) == "conflicting_options");
}

KX_TEST(unit_cli_legacy_flags_behaviour_kept) {
    // The M01 programs use parse_flags; their messages are part of the CLI tests.
    const std::array<kernivex::core::FlagSpec, 2> flags{{{"--help", "-h"}, {"--json", ""}}};
    const std::array<kernivex::core::PlannedOption, 1> planned{{{"--input", "M11"}}};
    auto run = [&](std::vector<std::string> arguments) {
        return kernivex::core::parse_flags(arguments, flags, planned);
    };
    KX_CHECK(run({"-h", "--json"}).ok());
    KX_CHECK(run({"--bogus"}).message == "unknown option '--bogus'");
    KX_CHECK(run({"--json=1"}).message == "option '--json' does not take a value");
    KX_CHECK(contains(run({"--input", "x"}).message, "planned for milestone M11"));
    KX_CHECK(run({"--help", "-h"}).error == CliErrorKind::DuplicateOption);  // M02 policy
}
