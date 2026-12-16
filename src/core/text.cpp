// KERNIVEX - text helpers implementation.
#include "kernivex/core/text.hpp"

#include "kernivex/core/platform.hpp"

#include <climits>

namespace kernivex::core {

std::string to_utf8(std::wstring_view wide) {
    if (wide.empty()) {
        return {};
    }
    if (wide.size() > static_cast<std::size_t>(INT_MAX)) {
        return {};
    }
    const int wide_length = static_cast<int>(wide.size());
    const int needed = ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), wide_length, nullptr, 0,
                                             nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string result(static_cast<std::size_t>(needed), '\0');
    const int written = ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), wide_length, result.data(),
                                              needed, nullptr, nullptr);
    if (written <= 0) {
        return {};
    }
    result.resize(static_cast<std::size_t>(written));
    return result;
}

std::wstring to_wide(std::string_view utf8) {
    if (utf8.empty()) {
        return {};
    }
    if (utf8.size() > static_cast<std::size_t>(INT_MAX)) {
        return {};
    }
    const int utf8_length = static_cast<int>(utf8.size());
    const int needed = ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), utf8_length, nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring result(static_cast<std::size_t>(needed), L'\0');
    const int written =
        ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), utf8_length, result.data(), needed);
    if (written <= 0) {
        return {};
    }
    result.resize(static_cast<std::size_t>(written));
    return result;
}

std::vector<std::string> utf8_arguments(int argc, wchar_t** argv) {
    std::vector<std::string> arguments;
    if (argc <= 1 || argv == nullptr) {
        return arguments;
    }
    arguments.reserve(static_cast<std::size_t>(argc - 1));
    for (int index = 1; index < argc; ++index) {
        arguments.push_back(argv[index] != nullptr ? to_utf8(argv[index]) : std::string{});
    }
    return arguments;
}

std::string win32_error_message(unsigned long error_code) {
    wchar_t* buffer = nullptr;
    const DWORD length = ::FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, static_cast<DWORD>(error_code), 0, reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    if (length == 0 || buffer == nullptr) {
        return "unknown error";
    }
    std::wstring message(buffer, length);
    ::LocalFree(buffer);
    while (!message.empty() &&
           (message.back() == L'\r' || message.back() == L'\n' || message.back() == L' ')) {
        message.pop_back();
    }
    return to_utf8(message);
}

std::string describe_win32_error(unsigned long error_code) {
    return "error " + std::to_string(error_code) + " (" + win32_error_message(error_code) + ")";
}

}  // namespace kernivex::core
