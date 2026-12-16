// KERNIVEX - runs all probes and formats the report as text or JSON.
#include "probe_internal.hpp"

#include "kernivex/build_info.hpp"
#include "kernivex/core/json_writer.hpp"

#include <cstdio>
#include <exception>

namespace kernivex::telemetry {

using namespace detail;

std::size_t CapabilityReport::core_total() const {
    std::size_t total = 0;
    for (const ProbeResult& probe : probes) {
        if (!probe.optional) {
            ++total;
        }
    }
    return total;
}

std::size_t CapabilityReport::core_supported() const {
    std::size_t supported = 0;
    for (const ProbeResult& probe : probes) {
        if (!probe.optional && probe.status == ProbeStatus::Supported) {
            ++supported;
        }
    }
    return supported;
}

bool CapabilityReport::core_all_supported() const {
    return core_total() > 0 && core_supported() == core_total();
}

const ProbeResult* CapabilityReport::find(std::string_view id) const {
    for (const ProbeResult& probe : probes) {
        if (probe.id == id) {
            return &probe;
        }
    }
    return nullptr;
}

CapabilityReport run_capability_probes(std::string tool_name, const ProbeRunOptions& options) {
    using ProbeFunction = ProbeResult (*)();
    struct Entry {
        const char* id;
        ProbeFunction function;
    };
    // Core probes first, the optional I/O ring probe last.
    static constexpr Entry kProbes[] = {
        {"process_creation", &probe_process_creation},
        {"named_pipe", &probe_named_pipe},
        {"loopback_socket", &probe_loopback_socket},
        {"shared_memory", &probe_shared_memory},
        {"named_event", &probe_named_event},
        {"named_semaphore", &probe_named_semaphore},
        {"qpc", &probe_qpc},
        {"waitable_timer", &probe_waitable_timer},
        {"overlapped_io", &probe_overlapped_io},
        {"cancel_io", &probe_cancel_io},
        {"iocp", &probe_iocp},
        {"ioring", &probe_ioring},
    };

    CapabilityReport report;
    report.tool_name = std::move(tool_name);
    report.system = collect_system_info();

    for (const Entry& entry : kProbes) {
        if (options.verbose) {
            std::fprintf(stderr, "[probe] %s ...\n", entry.id);
            std::fflush(stderr);
        }
        const std::int64_t start = qpc_now();
        ProbeResult result;
        try {
            result = entry.function();
        } catch (const std::exception& exception) {
            result = make_result(entry.id, entry.id);
            set_failed_message(result, std::string("unexpected C++ exception: ") + exception.what());
        } catch (...) {
            result = make_result(entry.id, entry.id);
            set_failed_message(result, "unexpected unknown C++ exception");
        }
        result.elapsed_ms = qpc_elapsed_ms(start, qpc_now());
        if (options.verbose) {
            std::fprintf(stderr, "[probe] %s -> %s (%.1f ms)\n", entry.id,
                         std::string(to_string(result.status)).c_str(), result.elapsed_ms);
            std::fflush(stderr);
        }
        report.probes.push_back(std::move(result));
    }
    return report;
}

namespace {

void write_fact_value(core::JsonWriter& json, const ProbeFact& fact) {
    switch (fact.kind) {
        case ProbeFact::Kind::String: json.string_value(fact.text); break;
        case ProbeFact::Kind::Integer: json.int_value(fact.integer); break;
        case ProbeFact::Kind::Unsigned: json.uint_value(fact.unsigned_integer); break;
        case ProbeFact::Kind::Boolean: json.bool_value(fact.boolean); break;
        case ProbeFact::Kind::Double: json.double_value(fact.real); break;
    }
}

std::string fact_text(const ProbeFact& fact) {
    switch (fact.kind) {
        case ProbeFact::Kind::String: return fact.text;
        case ProbeFact::Kind::Integer: return std::to_string(fact.integer);
        case ProbeFact::Kind::Unsigned: return std::to_string(fact.unsigned_integer);
        case ProbeFact::Kind::Boolean: return fact.boolean ? "true" : "false";
        case ProbeFact::Kind::Double: {
            char buffer[64];
            std::snprintf(buffer, sizeof(buffer), "%.3f", fact.real);
            return buffer;
        }
    }
    return {};
}

std::string upper(std::string_view text) {
    std::string result(text);
    for (char& character : result) {
        if (character >= 'a' && character <= 'z') {
            character = static_cast<char>(character - 'a' + 'A');
        }
    }
    return result;
}

std::string pad(std::string text, std::size_t width) {
    if (text.size() < width) {
        text.append(width - text.size(), ' ');
    }
    return text;
}

}  // namespace

std::string format_report_json(const CapabilityReport& report) {
    core::JsonWriter json;
    json.begin_object();
    json.key("schema").string_value("kernivex.capabilities.v1");
    json.key("tool").string_value(report.tool_name);
    json.key("version").string_value(build_info::kVersion);
    json.key("milestone").string_value(build_info::kMilestone);

    json.key("build").begin_object();
    json.key("build_type").string_value(build_info::kBuildType);
    json.key("compiler_id").string_value(build_info::kCompilerId);
    json.key("compiler_version").string_value(build_info::kCompilerVersion);
    json.key("target_architecture").string_value(build_info::kTargetArchitecture);
    json.key("cmake_version").string_value(build_info::kCMakeVersion);
    json.end_object();

    const SystemInfo& system = report.system;
    json.key("system").begin_object();
    json.key("windows_build").string_value(system.windows_build);
    json.key("windows_display_version").string_value(system.windows_display_version);
    json.key("processor_architecture").string_value(system.processor_architecture);
    json.key("logical_processors").uint_value(system.logical_processors);
    json.key("total_physical_memory_bytes").uint_value(system.total_physical_memory_bytes);
    json.key("elevated");
    if (system.elevation_known) {
        json.bool_value(system.elevated);
    } else {
        json.null_value();
    }
    json.key("process_id").uint_value(system.process_id);
    json.end_object();

    const ProbeResult* ioring = report.find("ioring");
    json.key("summary").begin_object();
    json.key("core_total").uint_value(report.core_total());
    json.key("core_supported").uint_value(report.core_supported());
    json.key("core_all_supported").bool_value(report.core_all_supported());
    json.key("ioring_optional_status")
        .string_value(ioring != nullptr ? to_string(ioring->status) : "not_run");
    json.end_object();

    json.key("probes").begin_array();
    for (const ProbeResult& probe : report.probes) {
        json.begin_object();
        json.key("id").string_value(probe.id);
        json.key("title").string_value(probe.title);
        json.key("optional").bool_value(probe.optional);
        json.key("status").string_value(to_string(probe.status));
        json.key("detail").string_value(probe.detail);
        json.key("win32_error").uint_value(probe.win32_error);
        json.key("hresult").int_value(probe.hresult);
        json.key("elapsed_ms").double_value(probe.elapsed_ms);
        json.key("facts").begin_object();
        for (const ProbeFact& fact : probe.facts) {
            json.key(fact.key);
            write_fact_value(json, fact);
        }
        json.end_object();
        json.end_object();
    }
    json.end_array();

    json.key("not_probed_in_m01").begin_array();
    json.string_value("etw_tracing (planned M19; needs administrator or Performance Log Users rights)");
    json.end_array();

    json.end_object();
    return json.str();
}

std::string format_report_text(const CapabilityReport& report, bool verbose) {
    const SystemInfo& system = report.system;
    std::string text;
    text += "KERNIVEX capability probe - " + report.tool_name + " " + build_info::kVersion +
            " (" + build_info::kMilestone + ")\n";
    text += "Build: " + std::string(build_info::kCompilerId) + " " + build_info::kCompilerVersion +
            ", target " + build_info::kTargetArchitecture + ", " + build_info::kBuildType + "\n";

    char memory[64];
    std::snprintf(memory, sizeof(memory), "%.1f GiB",
                  static_cast<double>(system.total_physical_memory_bytes) / (1024.0 * 1024.0 * 1024.0));
    text += "System: Windows build " + system.windows_build + " (" + system.windows_display_version +
            "), " + system.processor_architecture + ", " +
            std::to_string(system.logical_processors) + " logical processors, " + memory +
            " RAM, administrator: " +
            (system.elevation_known ? (system.elevated ? "yes" : "no") : "unknown") + "\n\n";

    text += pad("PROBE", 24) + pad("STATUS", 13) + pad("TIME", 12) + "DETAIL\n";
    for (const ProbeResult& probe : report.probes) {
        char time[32];
        std::snprintf(time, sizeof(time), "%.1f ms", probe.elapsed_ms);
        const std::string name = probe.optional ? probe.id + " (optional)" : probe.id;
        text += pad(name, 24) + pad(upper(to_string(probe.status)), 13) + pad(time, 12) +
                probe.detail + "\n";
        if (verbose) {
            for (const ProbeFact& fact : probe.facts) {
                text += "      " + fact.key + " = " + fact_text(fact) + "\n";
            }
        }
    }

    const ProbeResult* ioring = report.find("ioring");
    text += "\nSummary: " + std::to_string(report.core_supported()) + "/" +
            std::to_string(report.core_total()) + " core capabilities supported. ";
    text += "I/O ring (optional): " +
            std::string(ioring != nullptr ? to_string(ioring->status) : "not run") + ".\n";
    text += report.core_all_supported()
                ? "Result: all core capabilities available (exit code 0).\n"
                : "Result: at least one core capability is unavailable (exit code 5).\n";
    text += "Not probed in M01: ETW tracing (planned for M19).\n";
    return text;
}

}  // namespace kernivex::telemetry
