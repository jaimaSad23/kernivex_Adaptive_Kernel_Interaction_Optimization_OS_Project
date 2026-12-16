// KERNIVEX - structured error handling (M02).
//
// An Error records WHAT failed (the operation name), in WHICH error domain,
// and the ORIGINAL code, unchanged:
//
//   Domain    Code type        Where it comes from
//   Win32     unsigned long    GetLastError() or a function's returned error
//   Winsock   int              WSAGetLastError() or WSAStartup's return value
//   HResult   long (HRESULT)   COM-style results, e.g. the I/O ring API
//   Kernivex  -                errors detected by KERNIVEX itself (usage,
//                              integrity, timeout ...), with a message
//
// HRESULT is never stored as a Win32 code: 0x80070005 (E_ACCESSDENIED) and
// Win32 error 5 (ERROR_ACCESS_DENIED) describe the same problem but are
// different numbers in different domains.
//
// Capturing the last error correctly
// ----------------------------------
// GetLastError()/WSAGetLastError() return a per-thread value that ANY later
// Windows call (even an allocation) may overwrite. Therefore:
//   * Call Error::last_win32("CreateEventW") IMMEDIATELY after the failing
//     call, before any other work. The operation name is a const char* so that
//     no std::string is built (no allocation) before the code is captured.
//   * Or capture the code yourself first:  const DWORD e = ::GetLastError();
//     and later use Error::win32("CreateEventW", e).
//
// Exit codes follow docs/project_spec.md section 6.4 (exit_codes.hpp).
#pragma once

#include "kernivex/core/exit_codes.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <variant>

namespace kernivex::core {

enum class ErrorDomain { None, Win32, Winsock, HResult, Kernivex };

class Error {
public:
    Error() = default;  // "no error"

    // Win32 code obtained earlier (e.g. returned by WSAStartup or captured by you).
    static Error win32(const char* operation, unsigned long code,
                       int exit_code = exit_code::kRuntimeError);
    static Error winsock(const char* operation, int code, int exit_code = exit_code::kRuntimeError);
    static Error hresult(const char* operation, long hresult, int exit_code = exit_code::kRuntimeError);
    static Error kernivex(const char* operation, std::string message, int exit_code);

    // Read GetLastError()/WSAGetLastError() FIRST, then build the Error.
    static Error last_win32(const char* operation, int exit_code = exit_code::kRuntimeError);
    static Error last_winsock(const char* operation, int exit_code = exit_code::kRuntimeError);

    [[nodiscard]] bool is_error() const noexcept { return domain_ != ErrorDomain::None; }
    explicit operator bool() const noexcept { return is_error(); }

    [[nodiscard]] ErrorDomain domain() const noexcept { return domain_; }
    // Win32/Winsock code (0 for other domains).
    [[nodiscard]] std::int64_t code() const noexcept { return code_; }
    // HRESULT value (0 for other domains).
    [[nodiscard]] long hresult_value() const noexcept { return hresult_; }
    [[nodiscard]] const std::string& operation() const noexcept { return operation_; }
    [[nodiscard]] const std::string& detail() const noexcept { return detail_; }
    [[nodiscard]] int exit_code() const noexcept { return exit_code_; }

    // System text for the code (FormatMessageW), or the KERNIVEX message.
    [[nodiscard]] std::string message() const;

    // One line, e.g. "CreateEventW failed: Win32 error 5 (Access is denied.)"
    [[nodiscard]] std::string to_string() const;

    // Adds extra context ("while opening the control pipe"); keeps the code.
    Error& with_detail(std::string text);

private:
    ErrorDomain domain_ = ErrorDomain::None;
    std::int64_t code_ = 0;
    long hresult_ = 0;
    std::string operation_;
    std::string detail_;
    int exit_code_ = exit_code::kSuccess;
};

[[nodiscard]] const char* to_string(ErrorDomain domain) noexcept;

// "0x80070005"
[[nodiscard]] std::string format_hresult(long hresult);

// A value or an Error (C++20 has no std::expected).
template <typename T>
class [[nodiscard]] Result {
public:
    Result(T value) : storage_(std::in_place_index<0>, std::move(value)) {}  // NOLINT(implicit)
    Result(Error error) : storage_(std::in_place_index<1>, std::move(error)) {}  // NOLINT(implicit)

    [[nodiscard]] bool ok() const noexcept { return storage_.index() == 0; }
    explicit operator bool() const noexcept { return ok(); }

    // Precondition: ok(). Calling value() on an error throws std::bad_variant_access.
    [[nodiscard]] T& value() & { return std::get<0>(storage_); }
    [[nodiscard]] const T& value() const& { return std::get<0>(storage_); }
    [[nodiscard]] T&& value() && { return std::get<0>(std::move(storage_)); }

    // Precondition: !ok().
    [[nodiscard]] const Error& error() const& { return std::get<1>(storage_); }

private:
    std::variant<T, Error> storage_;
};

template <>
class [[nodiscard]] Result<void> {
public:
    Result() = default;  // success
    Result(Error error) : error_(std::move(error)) {}  // NOLINT(implicit)

    [[nodiscard]] bool ok() const noexcept { return !error_.has_value() || !error_->is_error(); }
    explicit operator bool() const noexcept { return ok(); }
    [[nodiscard]] const Error& error() const { return *error_; }

private:
    std::optional<Error> error_;
};

}  // namespace kernivex::core
