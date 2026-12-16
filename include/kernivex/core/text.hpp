// KERNIVEX - small text helpers (UTF-16 <-> UTF-8, Win32 error messages).
//
// Windows APIs with a "W" suffix use UTF-16 (wchar_t). KERNIVEX prints and
// stores text as UTF-8 (char). These helpers convert between the two.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace kernivex::core {

// Converts UTF-16 to UTF-8. Invalid input characters become U+FFFD.
std::string to_utf8(std::wstring_view wide);

// Converts UTF-8 to UTF-16.
std::wstring to_wide(std::string_view utf8);

// Converts wmain's argv (skipping argv[0], the program path) to UTF-8 strings.
std::vector<std::string> utf8_arguments(int argc, wchar_t** argv);

// Returns the system's text for a Win32 or Winsock error code, without the
// trailing line break, or "unknown error" if Windows has no text for it.
std::string win32_error_message(unsigned long error_code);

// "error 5 (Access is denied.)"
std::string describe_win32_error(unsigned long error_code);

}  // namespace kernivex::core
