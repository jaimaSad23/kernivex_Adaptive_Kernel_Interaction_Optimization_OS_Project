// KERNIVEX - kernivex_bench.exe entry point (Milestone M01).
//
// Available in M01:  --help, --version, --probe-capabilities [--json] [--verbose]
// Everything else in the benchmark contract (docs/project_spec.md section 6.1)
// is recognised but rejected with exit code 2 until its milestone is built.
#include "kernivex/build_info.hpp"
#include "kernivex/core/cli.hpp"
#include "kernivex/core/exit_codes.hpp"
#include "kernivex/core/text.hpp"
#include "kernivex/telemetry/capabilities.hpp"

#include <array>
#include <cstdio>
#include <string>

namespace {

constexpr const char* kProgram = "kernivex_bench";

constexpr std::array<kernivex::core::FlagSpec, 5> kSupported{{
    {"--help", "-h"},
    {"--version", ""},
    {"--probe-capabilities", ""},
    {"--json", ""},
    {"--verbose", ""},
}};

constexpr std::array<kernivex::core::PlannedOption, 15> kPlanned{{
    {"--mode", "M08"},
    {"--transport", "M08"},
    {"--workload", "M08"},
    {"--messages", "M08"},
    {"--size", "M08"},
    {"--batch", "M09"},
    {"--seed", "M08"},
    {"--deadline-us", "M08"},
    {"--exec", "M10"},
    {"--max-wait-us", "M09"},
    {"--queue-depth", "M10"},
    {"--notify", "M09"},
    {"--consumer-delay-us", "M08"},
    {"--calibration", "M15"},
    {"--timeout-s", "M08"},
}};

void print_usage() {
    std::printf(
        "Usage: kernivex_bench [options]\n"
        "\n"
        "KERNIVEX benchmark tool, version %s (milestone %s).\n"
        "\n"
        "Available now (M01):\n"
        "  -h, --help               Show this help and exit (exit code 0).\n"
        "      --version            Show the version and build information and exit.\n"
        "      --probe-capabilities Test which Windows features KERNIVEX needs actually work\n"
        "                           on this computer. Exit code 0 if all 11 core features\n"
        "                           work, 5 if any core feature is unavailable. The Windows\n"
        "                           I/O Ring check is optional and never changes the exit code.\n"
        "      --json               With --probe-capabilities: print one JSON document on\n"
        "                           stdout instead of a table.\n"
        "      --verbose            With --probe-capabilities: show progress on stderr and\n"
        "                           every measured fact in the table.\n"
        "\n"
        "Planned benchmark options (recognised, NOT implemented yet; using them exits with code 2):\n"
        "  --mode static|fixed|queue-adaptive|drab|threshold-migration|camo|independent|\n"
        "         jaco|predictive|jaco-x                                     (from M08)\n"
        "  --transport pipe|socket|shm   --workload steady|bursty|mixed|alternating|\n"
        "                                deadline|slow-consumer             (from M08)\n"
        "  --messages N  --size N  --seed N  --deadline-us N  --timeout-s N  (from M08)\n"
        "  --consumer-delay-us N                                             (from M08)\n"
        "  --batch N  --max-wait-us N  --notify per-message|per-batch|sleep-flag|grouped (M09)\n"
        "  --exec sync|iocp  --queue-depth N                                 (from M10)\n"
        "  --calibration PATH                                                (from M15)\n"
        "\n"
        "Exit codes: 0 success, 1 runtime error, 2 usage error, 3 integrity failure,\n"
        "            4 timeout, 5 capability unsupported, 6 migration ambiguous.\n"
        "Output rule: with --json, stdout holds exactly one JSON document; messages go to stderr.\n",
        kernivex::build_info::kVersion, kernivex::build_info::kMilestone);
}

void print_version() {
    std::printf("%s %s (milestone %s, %s build, %s %s, target %s)\n", kProgram,
                kernivex::build_info::kVersion, kernivex::build_info::kMilestone,
                kernivex::build_info::kBuildType, kernivex::build_info::kCompilerId,
                kernivex::build_info::kCompilerVersion, kernivex::build_info::kTargetArchitecture);
}

int usage_error(const std::string& message) {
    std::fprintf(stderr, "%s: error: %s\nRun '%s --help' for usage.\n", kProgram, message.c_str(),
                 kProgram);
    return kernivex::exit_code::kUsageError;
}

}  // namespace

int wmain(int argc, wchar_t* argv[]) {
    // Must be first: the process-creation probe starts this program as a child.
    if (kernivex::telemetry::is_probe_child_invocation(argc, argv)) {
        return kernivex::telemetry::kProbeChildExitCode;
    }

    const std::vector<std::string> arguments = kernivex::core::utf8_arguments(argc, argv);
    const kernivex::core::CliParseResult parsed =
        kernivex::core::parse_flags(arguments, kSupported, kPlanned);
    if (!parsed.ok()) {
        return usage_error(parsed.message);
    }

    if (parsed.has("--help")) {
        print_usage();
        return kernivex::exit_code::kSuccess;
    }
    if (parsed.has("--version")) {
        print_version();
        return kernivex::exit_code::kSuccess;
    }

    if (parsed.has("--probe-capabilities")) {
        kernivex::telemetry::ProbeRunOptions options;
        options.verbose = parsed.has("--verbose");
        const kernivex::telemetry::CapabilityReport report =
            kernivex::telemetry::run_capability_probes(kProgram, options);

        if (parsed.has("--json")) {
            const std::string json = kernivex::telemetry::format_report_json(report);
            std::fwrite(json.data(), 1, json.size(), stdout);
            std::fputc('\n', stdout);
        } else {
            const std::string text = kernivex::telemetry::format_report_text(report, options.verbose);
            std::fwrite(text.data(), 1, text.size(), stdout);
        }
        std::fflush(stdout);
        return report.core_all_supported() ? kernivex::exit_code::kSuccess
                                           : kernivex::exit_code::kCapabilityUnsupported;
    }

    if (parsed.has("--json") || parsed.has("--verbose")) {
        return usage_error(
            "--json and --verbose need --probe-capabilities in M01 (benchmark runs arrive in M08)");
    }
    return usage_error(
        "no action given. Benchmark runs are not implemented in M01 (planned from M08); "
        "use --help or --probe-capabilities");
}
