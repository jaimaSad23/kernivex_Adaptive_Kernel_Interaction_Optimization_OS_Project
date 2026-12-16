// KERNIVEX - kernivex_demo.exe entry point (Milestone M01).
//
// The log-processing demonstration itself is built in M11. In M01 this
// program only proves that the executable builds and that its command-line
// handling follows the contract: --help and --version work, and every other
// option is rejected explicitly with exit code 2.
#include "kernivex/build_info.hpp"
#include "kernivex/core/cli.hpp"
#include "kernivex/core/exit_codes.hpp"
#include "kernivex/core/text.hpp"
#include "kernivex/telemetry/capabilities.hpp"

#include <array>
#include <cstdio>
#include <string>

namespace {

constexpr const char* kProgram = "kernivex_demo";

constexpr std::array<kernivex::core::FlagSpec, 2> kSupported{{
    {"--help", "-h"},
    {"--version", ""},
}};

constexpr std::array<kernivex::core::PlannedOption, 8> kPlanned{{
    {"--input", "M11"},
    {"--generate-lines", "M11"},
    {"--mode", "M11"},
    {"--transport", "M11"},
    {"--seed", "M11"},
    {"--exec", "M11"},
    {"--timeout-s", "M11"},
    {"--json", "M11"},
}};

void print_usage() {
    std::printf(
        "Usage: kernivex_demo [options]\n"
        "\n"
        "KERNIVEX log-processing demonstration, version %s (milestone %s).\n"
        "The demonstration itself is planned for milestone M11.\n"
        "\n"
        "Available now (M01):\n"
        "  -h, --help      Show this help and exit (exit code 0).\n"
        "      --version   Show the version and build information and exit.\n"
        "\n"
        "Planned options (recognised, NOT implemented yet; using them exits with code 2):\n"
        "  --input PATH | --generate-lines N   --mode MODE   --transport pipe|socket|shm\n"
        "  --seed N   --exec sync|iocp   --timeout-s N   --json                (from M11)\n"
        "\n"
        "To check this computer's Windows capabilities, run:\n"
        "  kernivex_bench --probe-capabilities\n",
        kernivex::build_info::kVersion, kernivex::build_info::kMilestone);
}

int usage_error(const std::string& message) {
    std::fprintf(stderr, "%s: error: %s\nRun '%s --help' for usage.\n", kProgram, message.c_str(),
                 kProgram);
    return kernivex::exit_code::kUsageError;
}

}  // namespace

int wmain(int argc, wchar_t* argv[]) {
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
        std::printf("%s %s (milestone %s, %s build, %s %s, target %s)\n", kProgram,
                    kernivex::build_info::kVersion, kernivex::build_info::kMilestone,
                    kernivex::build_info::kBuildType, kernivex::build_info::kCompilerId,
                    kernivex::build_info::kCompilerVersion,
                    kernivex::build_info::kTargetArchitecture);
        return kernivex::exit_code::kSuccess;
    }
    return usage_error(
        "no action given. The log-processing demo is not implemented in M01 (planned for M11); "
        "use --help");
}
