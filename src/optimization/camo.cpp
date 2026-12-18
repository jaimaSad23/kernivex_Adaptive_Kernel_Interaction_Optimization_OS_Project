#include "kernivex/optimization/camo.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
namespace kernivex::optimization {
namespace {
using transport::Kind;
bool valid(Kind k) noexcept {return k>=Kind::pipe&&k<=Kind::shm;}
std::size_t index(Kind k) noexcept {return static_cast<std::size_t>(k)-1;}
bool nonnegative(double v) noexcept {return std::isfinite(v)&&v>=0;}
}
std::optional<double> ConservativeRate::observe(std::uint64_t offered,std::uint64_t elapsed_us) noexcept {
    if(!elapsed_us){reset();return {};}
    rates_[next_]=static_cast<double>(offered)*1e6/static_cast<double>(elapsed_us);
    next_=(next_+1)%rates_.size();if(count_<rates_.size())++count_;
    if(count_<rates_.size())return {};
    return 0.8*(*(std::min_element)(rates_.begin(),rates_.end()));
}
TransportCosts provisional_costs(double rate_lo,double mean_size,double mean_batch) noexcept {
    if(!nonnegative(rate_lo)||!nonnegative(mean_size)||!std::isfinite(mean_batch)||mean_batch<1)
        return { -1,-1,-1 };
    const auto load=(std::min)(rate_lo/50000.0,2.0);
    const auto idle=1.0-(std::min)(rate_lo/20000.0,1.0);
    // Priors only; units microsecond-equivalent per delivered message.
    return {1.5+18.0/mean_batch+0.001*mean_size+3.0*load,
            2.5+22.0/mean_batch+0.0015*mean_size+4.0*load,
            0.8+4.0/mean_batch+0.0005*mean_size+4.0*idle};
}
Camo::Camo() noexcept {
    for(auto& row:estimate_)row.fill(camo_seed_cost_us);
}
double Camo::estimate(Kind from,Kind to) const noexcept {
    return valid(from)&&valid(to)&&from!=to?estimate_[index(from)][index(to)]:0;
}
void Camo::warmup() noexcept {
    ++stats_.observations;++stats_.warmup;
    stats_.last_rate_lo=stats_.last_benefit_us=stats_.last_required_us=0;
    clear_streak();
}
CamoDecision Camo::observe(std::uint64_t now_us,Kind current,double rate_lo,
    const TransportCosts& costs,bool running,const std::array<bool,3>& eligible) noexcept {
    ++stats_.observations;
    stats_.last_rate_lo=stats_.last_benefit_us=stats_.last_required_us=0;
    auto hold=[&](CamoReason reason) {
        clear_streak();return CamoDecision{{},reason,stats_.last_benefit_us,stats_.last_required_us};
    };
    if(pending_to_) {++stats_.invalid;return hold(CamoReason::pending);}
    if(!running||!valid(current)||!nonnegative(rate_lo)||(have_time_&&now_us<=last_time_)||
       !std::all_of(costs.begin(),costs.end(),nonnegative)) {++stats_.invalid;return hold(CamoReason::invalid);}
    have_time_=true;last_time_=now_us;stats_.last_rate_lo=rate_lo;
    // Select the best net conservative benefit across feasible transport pairs.
    std::optional<Kind> best;
    double best_net=0;
    for(auto target:{Kind::pipe,Kind::socket,Kind::shm}) {
        if(target==current||!eligible[index(target)])continue;
        const double benefit=(costs[index(current)]-costs[index(target)])*rate_lo*camo_horizon_s;
        const double required=(1+camo_margin)*estimate(current,target);
        if(!std::isfinite(benefit)||!std::isfinite(required)){++stats_.invalid;return hold(CamoReason::invalid);}
        if(benefit-required>best_net) {
            best_net=benefit-required;best=target;
            stats_.last_benefit_us=benefit;stats_.last_required_us=required;
        } else if(!best&&benefit>stats_.last_benefit_us) {
            stats_.last_benefit_us=benefit;stats_.last_required_us=required;
        }
    }
    if(!best){++stats_.insufficient;return hold(CamoReason::insufficient);}
    if(have_outcome_&&now_us-last_outcome_<cooldown_){++stats_.cooldown;return hold(CamoReason::cooldown);}
    if(candidate_!=best||candidate_from_!=current){candidate_=best;candidate_from_=current;streak_=0;}
    if(++streak_<3){++stats_.streak;return {{},CamoReason::streak,stats_.last_benefit_us,stats_.last_required_us};}
    pending_from_=current;pending_to_=best;clear_streak();++stats_.approvals;
    stats_.last_approved_benefit_us=stats_.last_benefit_us;stats_.last_approved_required_us=stats_.last_required_us;
    stats_.last_approved_rate_lo=rate_lo;
    return {best,CamoReason::approved,stats_.last_benefit_us,stats_.last_required_us};
}
bool Camo::record_outcome(std::uint64_t now_us,bool committed,double pause_us,std::uint64_t affected,double cpu_us) noexcept {
    if(!pending_from_||!pending_to_||!nonnegative(pause_us)||!nonnegative(cpu_us)||!affected||now_us<last_time_)return false;
    const double measured=pause_us*static_cast<double>(affected)+cpu_us;
    if(!nonnegative(measured))return false;
    auto& estimate=estimate_[index(*pending_from_)][index(*pending_to_)];
    estimate=0.75*estimate+0.25*measured; // alpha=1/4; observed per directed pair
    stats_.last_observed_cost_us=measured;stats_.last_estimate_us=estimate;
    stats_.last_affected=affected;stats_.last_cpu_us=cpu_us;
    if(committed){++stats_.commits;cooldown_=camo_cooldown_us;}
    else {++stats_.rollbacks;cooldown_=(std::min)(cooldown_*2,8*camo_cooldown_us);}
    stats_.active_cooldown_us=cooldown_;
    last_outcome_=now_us;have_outcome_=true;last_time_=now_us;have_time_=true;
    pending_from_.reset();pending_to_.reset();clear_streak();return true;
}
}
