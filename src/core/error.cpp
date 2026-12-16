// KERNIVEX - structured error handling implementation (M02).
#include "kernivex/core/error.hpp"

#include "kernivex/core/platform.hpp"
#include "kernivex/core/text.hpp"

#include <winsock2.h>

#include <cstdio>

namespace kernivex::core {

Error Error::win32(const char* operation, unsigned long code, int exit_code) {
    Error error;
    error.domain_ = ErrorDomain::Win32;
    error.code_ = static_cast<std::int64_t>(code);
    error.operation_ = operation != nullptr ? operation : "";
    error.exit_code_ = exit_code;
    return error;
}

Error Error::winsock(const char* operation, int code, int exit_code) {
    Error error;
    error.domain_ = ErrorDomain::Winsock;
    error.code_ = static_cast<std::int64_t>(code);
    error.operation_ = operation != nullptr ? operation : "";
    error.exit_code_ = exit_code;
    return error;
}

Error Error::hresult(const char* operation, long hresult, int exit_code) {
    Error error;
    error.domain_ = ErrorDomain::HResult;
    error.hresult_ = hresult;
    error.operation_ = operation != nullptr ? operation : "";
    error.exit_code_ = exit_code;
    return error;
}

Error Error::kernivex(const char* operation, std::string message, int exit_code) {
    Error error;
    error.domain_ = ErrorDomain::Kernivex;
    error.operation_ = operation != nullptr ? operation : "";
    error.detail_ = std::move(message);
    error.exit_code_ = exit_code;
    return error;
}

Error Error::last_win32(const char* operation, int exit_code) {
    const DWORD code = ::GetLastError();  // first statement: nothing can overwrite it yet
    return win32(operation, code, exit_code);
}

Error Error::last_winsock(const char* operation, int exit_code) {
    const int code = ::WSAGetLastError();  // first statement
    return winsock(operation, code, exit_code);
}

std::string Error::message() const {
    switch (domain_) {
        case ErrorDomain::None: return "no error";
        case ErrorDomain::Win32:
        case ErrorDomain::Winsock:
            // Winsock codes (100xx) are system message ids too.
            return win32_error_message(static_cast<unsigned long>(code_));
        case ErrorDomain::HResult:
            // FormatMessageW understands many HRESULTs (e.g. 0x8007xxxx);
            // if it does not, win32_error_message returns "unknown error".
            return win32_error_message(static_cast<unsigned long>(hresult_));
        case ErrorDomain::Kernivex: return detail_;
    }
    return "unknown error";
}

std::string Error::to_string() const {
    if (domain_ == ErrorDomain::None) {
        return "no error";
    }
    std::string text = operation_.empty() ? std::string("operation") : operation_;
    text += " failed: ";
    switch (domain_) {
        case ErrorDomain::Win32:
            text += "Win32 error " + std::to_string(code_) + " (" + message() + ")";
            break;
        case ErrorDomain::Winsock:
            text += "Winsock error " + std::to_string(code_) + " (" + message() + ")";
            break;
        case ErrorDomain::HResult:
            text += "HRESULT " + format_hresult(hresult_) + " (" + message() + ")";
            break;
        case ErrorDomain::Kernivex:
            text += detail_;
            return text;
        case ErrorDomain::None:
            break;
    }
    if (!detail_.empty()) {
        text += " - " + detail_;
    }
    return text;
}

Error& Error::with_detail(std::string text) {
    if (domain_ == ErrorDomain::Kernivex) {
        detail_ += detail_.empty() ? text : " - " + text;
    } else {
        detail_ = detail_.empty() ? std::move(text) : detail_ + " - " + text;
    }
    return *this;
}

const char* to_string(ErrorDomain domain) noexcept {
    switch (domain) {
        case ErrorDomain::None: return "none";
        case ErrorDomain::Win32: return "win32";
        case ErrorDomain::Winsock: return "winsock";
        case ErrorDomain::HResult: return "hresult";
        case ErrorDomain::Kernivex: return "kernivex";
    }
    return "none";
}

std::string format_hresult(long hresult) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "0x%08lX", static_cast<unsigned long>(hresult));
    return buffer;
}

}  // namespace kernivex::core
