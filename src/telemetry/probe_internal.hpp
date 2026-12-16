// KERNIVEX - helpers shared by the probe source files (not a public header).
#pragma once

#include "kernivex/core/platform.hpp"
#include "kernivex/telemetry/capabilities.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace kernivex::telemetry::detail {

// Bounded waits used by all probes (milliseconds).
inline constexpr DWORD kShortWaitMs = 2000;
inline constexpr DWORD kLongWaitMs = 5000;

// "4242-1234567890-7": process id, QPC tick and a counter. Used to build
// object names that cannot clash with other programs or other probes.
std::wstring unique_suffix();

// %TEMP%\kernivex-probe-<suffix>.tmp
std::wstring temp_file_path(std::wstring_view tag);

ProbeResult make_result(std::string id, std::string title, bool optional = false);

// Marks the result Failed: "<what> failed: error N (message)".
void set_failed(ProbeResult& result, std::string_view what, unsigned long error_code);

// Marks the result Failed with a plain message (no Win32 error).
void set_failed_message(ProbeResult& result, std::string message);

void set_supported(ProbeResult& result, std::string detail);

void set_unsupported(ProbeResult& result, std::string detail, unsigned long error_code = 0);

// QueryPerformanceCounter helpers.
std::int64_t qpc_now();
std::int64_t qpc_frequency();
double qpc_elapsed_ms(std::int64_t start, std::int64_t end);

// Fills a buffer with a deterministic pattern that depends on the seed.
void fill_pattern(unsigned char* data, std::size_t size, std::uint32_t seed);

}  // namespace kernivex::telemetry::detail
