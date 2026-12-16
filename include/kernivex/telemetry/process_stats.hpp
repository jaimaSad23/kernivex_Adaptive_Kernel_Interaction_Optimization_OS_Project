#pragma once
#include "kernivex/core/error.hpp"
#include "kernivex/memory/budget.hpp"
namespace kernivex::telemetry {
struct ProcessStats {
    std::uint64_t cpu_100ns=0, private_peak=0, working_set_peak=0, handles_peak=0, buffer_peak=0;
    bool operator==(const ProcessStats&) const = default;
};
// CPU interval measured from first sample; private/handles are sampled peaks,
// working set is the OS-maintained process lifetime peak.
class ProcessMeter {
public:
    core::Result<void> sample(const memory::Budget& budget);
    [[nodiscard]] ProcessStats stats() const noexcept { return stats_; }
private:
    ProcessStats stats_{};
    std::uint64_t first_cpu_=0;
    bool started_=false;
};
}
