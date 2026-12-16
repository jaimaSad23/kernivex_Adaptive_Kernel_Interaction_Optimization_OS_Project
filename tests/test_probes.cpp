// KERNIVEX - M01 capability tests: each core probe must report "supported".
// The optional I/O ring test passes when the probe reports "supported" or
// "unsupported", and fails only when it reports "failed" (meaning the API exists
// but misbehaved, or the probe itself is wrong).
#include "test_framework.hpp"

#include "kernivex/telemetry/capabilities.hpp"

#include <cstdio>
#include <string>

using kernivex::telemetry::ProbeResult;
using kernivex::telemetry::ProbeStatus;

namespace {

void print_facts(const ProbeResult& result) {
    std::printf("  status: %s\n  detail: %s\n", std::string(to_string(result.status)).c_str(),
                result.detail.c_str());
    for (const auto& fact : result.facts) {
        std::printf("  fact: %s\n", fact.key.c_str());
    }
}

void require_supported(const ProbeResult& result) {
    print_facts(result);
    KX_CHECK_MSG(result.status == ProbeStatus::Supported,
                 "probe '" + result.id + "' reported " + std::string(to_string(result.status)) +
                     ": " + result.detail);
    KX_CHECK(!result.optional);
}

}  // namespace

KX_TEST(probe_process_creation) { require_supported(kernivex::telemetry::probe_process_creation()); }
KX_TEST(probe_named_pipe) { require_supported(kernivex::telemetry::probe_named_pipe()); }
KX_TEST(probe_loopback_socket) { require_supported(kernivex::telemetry::probe_loopback_socket()); }
KX_TEST(probe_shared_memory) { require_supported(kernivex::telemetry::probe_shared_memory()); }
KX_TEST(probe_named_event) { require_supported(kernivex::telemetry::probe_named_event()); }
KX_TEST(probe_named_semaphore) { require_supported(kernivex::telemetry::probe_named_semaphore()); }
KX_TEST(probe_qpc) { require_supported(kernivex::telemetry::probe_qpc()); }
KX_TEST(probe_waitable_timer) { require_supported(kernivex::telemetry::probe_waitable_timer()); }
KX_TEST(probe_overlapped_io) { require_supported(kernivex::telemetry::probe_overlapped_io()); }
KX_TEST(probe_cancel_io) { require_supported(kernivex::telemetry::probe_cancel_io()); }
KX_TEST(probe_iocp) { require_supported(kernivex::telemetry::probe_iocp()); }

KX_TEST(probe_ioring_optional) {
    const ProbeResult result = kernivex::telemetry::probe_ioring();
    print_facts(result);
    KX_CHECK(result.optional);
    KX_CHECK_MSG(result.status != ProbeStatus::Failed,
                 "optional I/O ring probe reported failed: " + result.detail);
}

KX_TEST(probe_report_has_all_probes) {
    kernivex::telemetry::ProbeRunOptions options;
    const auto report = kernivex::telemetry::run_capability_probes("kernivex_tests", options);
    KX_CHECK(report.probes.size() == 12);
    KX_CHECK(report.core_total() == 11);
    const char* ids[] = {"process_creation", "named_pipe", "loopback_socket", "shared_memory",
                         "named_event", "named_semaphore", "qpc", "waitable_timer",
                         "overlapped_io", "cancel_io", "iocp", "ioring"};
    for (const char* id : ids) {
        KX_CHECK_MSG(report.find(id) != nullptr, std::string("missing probe: ") + id);
    }
    KX_CHECK(report.find("ioring")->optional);
    const std::string json = kernivex::telemetry::format_report_json(report);
    KX_CHECK(json.rfind("{\"schema\":\"kernivex.capabilities.v1\"", 0) == 0);
    KX_CHECK(json.back() == '}');
}
