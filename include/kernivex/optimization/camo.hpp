#pragma once
#include "kernivex/transport/transport.hpp"
#include <array>
#include <optional>
namespace kernivex::optimization {
// All cost values are additive microsecond equivalents, NOT raw NT syscalls.
// M15 supplies optional calibrated scores and causal forecast lower bounds.
using TransportCosts=std::array<double,3>; // index Kind - 1
inline constexpr double camo_seed_cost_us=25000.0; // explicitly provisional
inline constexpr double camo_horizon_s=0.5;
inline constexpr double camo_margin=0.25;
inline constexpr std::uint64_t camo_cooldown_us=2000000;
enum class CamoReason { warmup, invalid, insufficient, streak, cooldown, approved, pending };
struct CamoDecision {
    std::optional<transport::Kind> target;
    CamoReason reason=CamoReason::warmup;
    double benefit_us=0, required_us=0;
};
struct CamoStats {
    std::uint64_t observations=0, warmup=0, invalid=0, insufficient=0, streak=0, cooldown=0, approvals=0;
    std::uint64_t commits=0, rollbacks=0, last_affected=0;
    double last_rate_lo=0,last_benefit_us=0,last_required_us=0,last_observed_cost_us=0,last_cpu_us=0,last_estimate_us=0;
    double last_approved_benefit_us=0,last_approved_required_us=0,last_approved_rate_lo=0;
    std::uint64_t active_cooldown_us=camo_cooldown_us;
};
// M14 temporary causal lower-rate proxy: 80% of the minimum of the last 3
// completed observations. Not a statistical prediction interval.
class ConservativeRate {
public:
    std::optional<double> observe(std::uint64_t offered,std::uint64_t elapsed_us) noexcept;
    void reset() noexcept {count_=0;next_=0;}
private:
    std::array<double,3> rates_{};
    std::size_t count_=0,next_=0;
};
// Provisional scores until the M15 machine calibration exists. Model uses
// measured mean record size/batch, not the generator's future schedule.
TransportCosts provisional_costs(double rate_lo,double mean_size,double mean_batch) noexcept;
// Stateful, bounded cost gate; pure logic, no Windows calls. Caller supplies
// monotonic relative time and must resolve each approval by record_outcome.
class Camo {
public:
    Camo() noexcept;
    CamoDecision observe(std::uint64_t now_us,transport::Kind current,double rate_lo,
        const TransportCosts& costs,bool running=true,
        const std::array<bool,3>& eligible={true,true,true}) noexcept;
    void restart_candidate() noexcept { clear_streak(); }
    void warmup() noexcept;
    bool record_outcome(std::uint64_t now_us, bool committed,double pause_us,
        std::uint64_t affected,double cpu_us) noexcept;
    [[nodiscard]] double estimate(transport::Kind from,transport::Kind to) const noexcept;
    [[nodiscard]] const CamoStats& stats() const noexcept {return stats_;}
private:
    void clear_streak() noexcept {candidate_.reset();streak_=0;}
    std::array<std::array<double,3>,3> estimate_{};
    std::optional<transport::Kind> candidate_,candidate_from_,pending_from_,pending_to_;
    unsigned streak_=0;
    bool have_time_=false,have_outcome_=false;
    std::uint64_t last_time_=0,last_outcome_=0,cooldown_=camo_cooldown_us;
    CamoStats stats_{};
};
}
