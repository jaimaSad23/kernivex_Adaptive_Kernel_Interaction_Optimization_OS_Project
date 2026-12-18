// KERNIVEX benchmark CLI: M01 probes and M08-M09 measured runtime.
#include "kernivex/build_info.hpp"
#include "kernivex/core/cli.hpp"
#include "kernivex/core/exit_codes.hpp"
#include "kernivex/core/text.hpp"
#include "kernivex/telemetry/capabilities.hpp"
#include "kernivex/runtime/benchmark.hpp"
#include <limits>
#include <exception>

#include <array>
#include <cstdio>
#include <string>

namespace {

constexpr const char* kProgram = "kernivex_bench";

using kernivex::core::OptionSpec;
using kernivex::core::OptionKind;
constexpr std::array kSupported{
    OptionSpec{"--help","-h"},OptionSpec{"--version",""},OptionSpec{"--probe-capabilities",""},
    OptionSpec{"--json",""},OptionSpec{"--verbose",""},
    OptionSpec{"--weight","",OptionKind::String},OptionSpec{"--ablation","",OptionKind::String},OptionSpec{"--contention","",OptionKind::String},OptionSpec{"--mode","",OptionKind::String},OptionSpec{"--transport","",OptionKind::String},
    OptionSpec{"--workload","",OptionKind::String},OptionSpec{"--exec","",OptionKind::String},
    OptionSpec{"--notify","",OptionKind::String},OptionSpec{"--calibration","",OptionKind::String},
    OptionSpec{"--messages","",OptionKind::Integer,1,10000000},OptionSpec{"--size","",OptionKind::Integer,1,16344},
    OptionSpec{"--batch","",OptionKind::Integer,1,128},OptionSpec{"--seed","",OptionKind::Integer,0,(std::numeric_limits<std::int64_t>::max)()},
    OptionSpec{"--deadline-us","",OptionKind::Integer,0,10000000},OptionSpec{"--max-wait-us","",OptionKind::Integer,0,100000},
    OptionSpec{"--queue-depth","",OptionKind::Integer,1,16},OptionSpec{"--consumer-delay-us","",OptionKind::Integer,0,100000},
    OptionSpec{"--timeout-s","",OptionKind::Integer,1,3600}
};


void print_usage() {
    std::printf(
        "Usage: kernivex_bench [options]\n"
        "\nKERNIVEX benchmark tool, version %s (milestone %s).\n"
        "  -h, --help                  Show help\n"
        "  --version                   Show version\n"
        "  --probe-capabilities        Run Windows capability probes\n"
        "  --json                      Emit one JSON document\n"
        "  --verbose                   Diagnostics on stderr\n"
        "\nBenchmark options (at least one required):\n"
        "  --mode static|fixed|queue-adaptive|drab|threshold-migration|camo|independent|jaco|predictive|jaco-x (default static)\n"
        "  --transport pipe|socket|shm (default pipe)\n"
        "  --workload steady|bursty|mixed|alternating|deadline|slow-consumer\n"
        "  --messages N                1..10000000, default 100000\n"
        "  --size N                    1..16344, default 256\n"
        "  --batch N                   1..128; static=1, fixed/threshold/CAMO default 16, queue-adaptive/DRAB cap default 128\n"
        "  --max-wait-us N             0..100000, fixed/threshold/CAMO default 500; DRAB cap default 2000; others 0\n"
        "  --seed N                    0..2^63-1, default 1\n"
        "  --deadline-us N             0..10000000, default 1000; 0 disables misses\n"
        "  --consumer-delay-us N       0..100000, slow-consumer default 50; otherwise 0\n"
        "  --notify per-message|per-batch|sleep-flag|grouped (SHM only)\n"
        "  --exec sync|iocp            IOCP for pipe/socket\n"
        "  --queue-depth 1             Ordered stream; independent reads use 1..16\n"
        "  --timeout-s N               1..3600, default 120\n"
        "  --calibration PATH          Measured calibration JSON for CAMO and M16 modes\n"
        "  --weight TERM-half|TERM-double (JACO-X sensitivity study)\n  --ablation none|no-depth|no-notify|no-uncertainty|no-prediction|no-migration|no-hysteresis (JACO-X)\n"
        "  --contention none|cpu|memory  controlled background load in a separate helper process\n"
        "Exit codes: 0 success, 1 runtime error, 2 usage error, 3 integrity failure,\n"
        "            4 timeout, 5 capability unsupported, 6 migration ambiguous.\n"
        "JSON stdout is separate from diagnostic stderr.\n",
        kernivex::build_info::kVersion,kernivex::build_info::kMilestone);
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
        kernivex::core::parse_command_line(arguments, kSupported, {});
    if (!parsed.ok()) {
        return usage_error(parsed.message);
    }

    const bool benchmark=!parsed.strings.empty()||!parsed.integers.empty();
    const int actions=int(parsed.has("--help"))+int(parsed.has("--version"))+int(parsed.has("--probe-capabilities"))+int(benchmark);
    if(actions>1) return usage_error("choose exactly one action");
    if ((parsed.has("--help")||parsed.has("--version"))&&(parsed.has("--json")||parsed.has("--verbose")))
        return usage_error("output modifiers need a benchmark or probe action");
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

    if (!benchmark) {
        if(parsed.has("--json")||parsed.has("--verbose")) return usage_error("--json and --verbose need --probe-capabilities or a benchmark option");
        return usage_error("no action given; use --help or specify benchmark options");
    }
    auto config=kernivex::runtime::parse_bench_config(parsed);
    if(!config) return usage_error(config.error().message());
    const auto& c=config.value();
    auto execute=[&]() -> kernivex::core::Result<kernivex::runtime::BenchResult> {
        try { return kernivex::runtime::run_benchmark(c); }
        catch(const std::exception& e) { return kernivex::core::Error::kernivex("benchmark",e.what(),kernivex::exit_code::kRuntimeError); }
        catch(...) { return kernivex::core::Error::kernivex("benchmark","unexpected exception",kernivex::exit_code::kRuntimeError); }
    };
    if(parsed.has("--verbose")) std::fprintf(stderr,"Running %s / %s / %s (%llu messages)\n",
        kernivex::runtime::name(c.mode),kernivex::transport::name(c.kind),kernivex::workload::name(c.workload),
        static_cast<unsigned long long>(c.measurement.messages));
    auto result=execute();
    if(!result) {
        std::fprintf(stderr,"%s\n",result.error().to_string().c_str());
        if(parsed.has("--json")) { auto json=kernivex::runtime::bench_error_json(c,result.error());std::puts(json.c_str()); }
        return result.error().exit_code();
    }
    const auto& r=result.value();
    if(parsed.has("--json")) { auto json=kernivex::runtime::bench_json(c,r);std::puts(json.c_str()); }
    else {
        std::printf("KERNIVEX %s (%s): %s / %s / %s\n",kernivex::build_info::kVersion,kernivex::build_info::kMilestone,
            kernivex::runtime::name(c.mode),kernivex::transport::name(c.kind),kernivex::workload::name(c.workload));
        std::printf("Integrity verified: %llu messages, %llu bytes, checksum %llu\n",
            static_cast<unsigned long long>(r.consumer.count),static_cast<unsigned long long>(r.consumer.payload_bytes),static_cast<unsigned long long>(r.consumer.checksum));
        std::printf("Throughput: %.3f messages/s; P50/P95/P99/max: %.3f / %.3f / %.3f / %.3f us\n",
            static_cast<double>(r.consumer.count)*1e9/static_cast<double>(r.elapsed_ns),
            static_cast<double>(r.consumer.latency.p50)/1000,static_cast<double>(r.consumer.latency.p95)/1000,
            static_cast<double>(r.consumer.latency.p99)/1000,static_cast<double>(r.consumer.latency.max)/1000);
        std::printf("Deadline misses: %llu; batches: %llu; NT syscalls: unavailable (use --json for full metrics)\n",
            static_cast<unsigned long long>(r.consumer.deadline_misses),static_cast<unsigned long long>(r.batches));
    }
    return kernivex::exit_code::kSuccess;
}
