// KERNIVEX - Windows capability probes (Milestone M01).
//
// A "probe" actually calls the Windows API it is about and checks the result.
// It never assumes a feature works because the Windows version is new enough.
//
// Core probes (all must be "supported" for exit code 0):
//   process_creation, named_pipe, loopback_socket, shared_memory, named_event,
//   named_semaphore, qpc, waitable_timer, overlapped_io, cancel_io, iocp
// Optional probe (never changes the exit code):
//   ioring - Windows I/O Ring API, loaded at run time with GetProcAddress
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kernivex::telemetry {

// The process-creation probe starts the current executable again with this
// single argument; the child must exit immediately with kProbeChildExitCode.
inline constexpr const wchar_t* kProbeChildArgument = L"--probe-child";
inline constexpr int kProbeChildExitCode = 42;

// Every KERNIVEX executable calls this first in wmain:
//   if (is_probe_child_invocation(argc, argv)) return kProbeChildExitCode;
bool is_probe_child_invocation(int argc, wchar_t** argv);

enum class ProbeStatus {
    Supported,    // the API was exercised and behaved as documented
    Unsupported,  // the API or feature is not available on this system
    Failed,       // the API exists but did not behave as expected
};

std::string_view to_string(ProbeStatus status);

// One measured fact, e.g. {"frequency_hz", 10000000}.
struct ProbeFact {
    enum class Kind { String, Integer, Unsigned, Boolean, Double };

    std::string key;
    Kind kind = Kind::String;
    std::string text;
    std::int64_t integer = 0;
    std::uint64_t unsigned_integer = 0;
    bool boolean = false;
    double real = 0.0;

    static ProbeFact str(std::string key, std::string value);
    static ProbeFact i64(std::string key, std::int64_t value);
    static ProbeFact u64(std::string key, std::uint64_t value);
    static ProbeFact flag(std::string key, bool value);
    static ProbeFact f64(std::string key, double value);
};

struct ProbeResult {
    std::string id;           // stable identifier, e.g. "named_pipe"
    std::string title;        // short human-readable name
    bool optional = false;    // true only for "ioring"
    ProbeStatus status = ProbeStatus::Failed;
    std::string detail;       // one-line explanation of the outcome
    unsigned long win32_error = 0;  // last relevant Win32/Winsock error, 0 if none
    long hresult = 0;               // last relevant HRESULT (I/O ring), 0 if none
    double elapsed_ms = 0.0;        // wall-clock time spent in the probe
    std::vector<ProbeFact> facts;
};

// Individual probes (also called directly by kernivex_tests.exe).
ProbeResult probe_process_creation();
ProbeResult probe_named_pipe();
ProbeResult probe_loopback_socket();
ProbeResult probe_shared_memory();
ProbeResult probe_named_event();
ProbeResult probe_named_semaphore();
ProbeResult probe_qpc();
ProbeResult probe_waitable_timer();
ProbeResult probe_overlapped_io();
ProbeResult probe_cancel_io();
ProbeResult probe_iocp();
ProbeResult probe_ioring();

struct SystemInfo {
    std::string windows_build;          // e.g. "26300.1234" (build.UBR) or "unknown"
    std::string windows_display_version;  // e.g. "25H2" or "unknown"
    std::string processor_architecture;   // "x64", "arm64", ...
    std::uint32_t logical_processors = 0;
    std::uint64_t total_physical_memory_bytes = 0;
    bool elevated = false;               // true if running as administrator
    bool elevation_known = false;
    std::uint32_t process_id = 0;
};

SystemInfo collect_system_info();

struct CapabilityReport {
    std::string tool_name;  // "kernivex_bench", "kernivex_tests", ...
    SystemInfo system;
    std::vector<ProbeResult> probes;

    [[nodiscard]] std::size_t core_total() const;
    [[nodiscard]] std::size_t core_supported() const;
    [[nodiscard]] bool core_all_supported() const;
    [[nodiscard]] const ProbeResult* find(std::string_view id) const;
};

struct ProbeRunOptions {
    bool verbose = false;  // print progress lines to stderr
};

// Runs every probe (11 core, then the optional I/O ring probe), timing each one.
CapabilityReport run_capability_probes(std::string tool_name, const ProbeRunOptions& options);

// One JSON document (schema "kernivex.capabilities.v1"), no trailing newline.
std::string format_report_json(const CapabilityReport& report);

// Human-readable table; with verbose=true also lists every fact.
std::string format_report_text(const CapabilityReport& report, bool verbose);

}  // namespace kernivex::telemetry
