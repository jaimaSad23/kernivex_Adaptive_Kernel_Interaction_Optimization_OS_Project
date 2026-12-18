#pragma once
#include "kernivex/optimization/calibration.hpp"
#include "kernivex/optimization/camo.hpp"

namespace kernivex::optimization {
struct Setting {
    transport::Kind kind;
    unsigned batch, wait_us;
    transport::Notify notify=transport::Notify::sleep_flag;
    unsigned depth=1;
    bool operator==(const Setting&) const = default;
};
struct JointDecision {
    Setting local;
    std::optional<Setting> migration;
    unsigned evaluations=0;
    bool fallback=false;
};
struct JointOptions {
    std::array<double,7> weight_scales{1,1,1,1,1,1,1};
    bool extended=false, use_uncertainty=true, fixed_notify=false;
    // Ablations A5 (no-migration) and A6 (no-hysteresis); see docs/testing.md section 6.2.
    bool allow_migration=true, hysteresis=true;
    unsigned max_depth=1;
    double lower_rate=0,upper_rate=0;
    // Completed independent read-group wall times at depths 1, 2, 4, 8.
    std::array<double,4> read_group_us{};
};
class JointPolicy {
public:
    JointDecision choose(const CalibrationTable& table, Camo& gate, Setting current,
        unsigned batch_cap, unsigned wait_cap, std::uint64_t deadline_us, double rate,
        double size, std::uint64_t now_us, const JointOptions& options={});
    void expect_interval(const CalibrationTable&,Setting,double rate,double size);
    void observe_latency(double p99_us);
    std::uint64_t correction_samples() const noexcept { return correction_samples_; }
    void reset() noexcept { pending_.reset(); local_pending_.reset(); local_streak_=0; }
private:
    std::optional<Setting> pending_,local_pending_;
    unsigned local_streak_=0;
    std::array<double,3> correction_{1,1,1};
    double expected_us_=0;
    std::size_t expected_transport_=0;
    std::uint64_t correction_samples_=0;
};
}
