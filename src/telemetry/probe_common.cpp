// KERNIVEX - shared probe helpers and small public helpers.
#include "probe_internal.hpp"

#include "kernivex/core/text.hpp"

#include <atomic>
#include <cwchar>

namespace kernivex::telemetry {

bool is_probe_child_invocation(int argc, wchar_t** argv) {
    return argc == 2 && argv != nullptr && argv[1] != nullptr &&
           std::wcscmp(argv[1], kProbeChildArgument) == 0;
}

std::string_view to_string(ProbeStatus status) {
    switch (status) {
        case ProbeStatus::Supported: return "supported";
        case ProbeStatus::Unsupported: return "unsupported";
        case ProbeStatus::Failed: return "failed";
    }
    return "failed";
}

ProbeFact ProbeFact::str(std::string key, std::string value) {
    ProbeFact fact;
    fact.key = std::move(key);
    fact.kind = Kind::String;
    fact.text = std::move(value);
    return fact;
}

ProbeFact ProbeFact::i64(std::string key, std::int64_t value) {
    ProbeFact fact;
    fact.key = std::move(key);
    fact.kind = Kind::Integer;
    fact.integer = value;
    return fact;
}

ProbeFact ProbeFact::u64(std::string key, std::uint64_t value) {
    ProbeFact fact;
    fact.key = std::move(key);
    fact.kind = Kind::Unsigned;
    fact.unsigned_integer = value;
    return fact;
}

ProbeFact ProbeFact::flag(std::string key, bool value) {
    ProbeFact fact;
    fact.key = std::move(key);
    fact.kind = Kind::Boolean;
    fact.boolean = value;
    return fact;
}

ProbeFact ProbeFact::f64(std::string key, double value) {
    ProbeFact fact;
    fact.key = std::move(key);
    fact.kind = Kind::Double;
    fact.real = value;
    return fact;
}

namespace detail {

std::wstring unique_suffix() {
    static std::atomic<unsigned long> counter{0};
    const unsigned long sequence = ++counter;
    return std::to_wstring(::GetCurrentProcessId()) + L"-" + std::to_wstring(qpc_now()) + L"-" +
           std::to_wstring(sequence);
}

std::wstring temp_file_path(std::wstring_view tag) {
    wchar_t directory[MAX_PATH + 2] = {};
    const DWORD length = ::GetTempPathW(MAX_PATH + 1, directory);
    std::wstring path;
    if (length == 0 || length > MAX_PATH + 1) {
        path = L".\\";
    } else {
        path.assign(directory, length);
    }
    path += L"kernivex-probe-";
    path += tag;
    path += L"-";
    path += unique_suffix();
    path += L".tmp";
    return path;
}

ProbeResult make_result(std::string id, std::string title, bool optional) {
    ProbeResult result;
    result.id = std::move(id);
    result.title = std::move(title);
    result.optional = optional;
    result.status = ProbeStatus::Failed;
    result.detail = "probe did not finish";
    return result;
}

void set_failed(ProbeResult& result, std::string_view what, unsigned long error_code) {
    result.status = ProbeStatus::Failed;
    result.win32_error = error_code;
    result.detail = std::string(what) + " failed: " + core::describe_win32_error(error_code);
}

void set_failed_message(ProbeResult& result, std::string message) {
    result.status = ProbeStatus::Failed;
    result.detail = std::move(message);
}

void set_supported(ProbeResult& result, std::string detail) {
    result.status = ProbeStatus::Supported;
    result.detail = std::move(detail);
}

void set_unsupported(ProbeResult& result, std::string detail, unsigned long error_code) {
    result.status = ProbeStatus::Unsupported;
    result.detail = std::move(detail);
    result.win32_error = error_code;
}

std::int64_t qpc_now() {
    LARGE_INTEGER value{};
    ::QueryPerformanceCounter(&value);
    return value.QuadPart;
}

std::int64_t qpc_frequency() {
    LARGE_INTEGER value{};
    ::QueryPerformanceFrequency(&value);
    return value.QuadPart;
}

double qpc_elapsed_ms(std::int64_t start, std::int64_t end) {
    const std::int64_t frequency = qpc_frequency();
    if (frequency <= 0) {
        return 0.0;
    }
    return static_cast<double>(end - start) * 1000.0 / static_cast<double>(frequency);
}

void fill_pattern(unsigned char* data, std::size_t size, std::uint32_t seed) {
    std::uint32_t state = seed * 2654435761u + 0x9E3779B9u;
    if (state == 0) {
        state = 1;  // xorshift must never start at zero
    }
    for (std::size_t index = 0; index < size; ++index) {
        // xorshift32: cheap, deterministic, good enough to detect corruption
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        data[index] = static_cast<unsigned char>(state & 0xFFu);
    }
}

}  // namespace detail
}  // namespace kernivex::telemetry
