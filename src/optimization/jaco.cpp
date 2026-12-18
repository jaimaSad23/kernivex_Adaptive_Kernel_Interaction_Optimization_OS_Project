#include "kernivex/optimization/jaco.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace kernivex::optimization {
using transport::Kind;
namespace {
constexpr std::array kinds{Kind::pipe,Kind::socket,Kind::shm};
constexpr auto notify=transport::Notify::sleep_flag;
constexpr double infinity=std::numeric_limits<double>::infinity();
struct Candidate { Setting setting{}; double score=infinity; };
double effective_batch(Setting x,double rate) {
    return std::min<double>(x.batch,1.0+rate*x.wait_us/1e6);
}
}
void JointPolicy::expect_interval(const CalibrationTable& table,Setting x,double rate,double size) {
    auto p=table.predict(x.kind,false,x.notify,size,effective_batch(x,rate),x.wait_us,rate,rate);
    expected_us_=p?p->latency_us:0;
    expected_transport_=static_cast<unsigned>(x.kind)-1;
}
void JointPolicy::observe_latency(double p99_us) {
    if(expected_us_>0 && std::isfinite(p99_us) && p99_us>=0) {
        double& k=correction_[expected_transport_];
        k=std::clamp(.8*k+.2*p99_us/expected_us_,.5,4.0);
        ++correction_samples_;
    }
    expected_us_=0;
}
JointDecision JointPolicy::choose(const CalibrationTable& table,Camo& gate,Setting current,
    unsigned batch_cap,unsigned wait_cap,std::uint64_t deadline_us,double rate,double size,std::uint64_t now_us,const JointOptions& options) {
    JointDecision decision{current,{}};
    auto fallback=[&] {
        reset();gate.warmup();decision.fallback=true;decision.local={current.kind,1,0,options.fixed_notify&&current.kind==Kind::shm?transport::Notify::per_batch:notify,1};return decision;
    };
    if(!std::isfinite(rate)||rate<=0||!batch_cap)return fallback();
    // Calibration contains per-bin summaries. Use the lowest observed sync P99
    // in the matching bin as a common reference for all candidates this window.
    const CalibrationProfile* ref=nullptr;
    for(auto kind:kinds) {
        auto profile=table.lookup(kind,false,notify,size);
        if(profile&&(!ref||profile->p99_us<ref->p99_us))ref=profile;
    }
    if(!ref)return fallback();
    const double latency_unit=std::max(1.0,ref->p99_us);
    const bool uncertain=options.extended&&options.use_uncertainty;
    const double upper=uncertain?options.upper_rate:rate;
    const double lower=uncertain?options.lower_rate:rate;
    if(!std::isfinite(lower)||!std::isfinite(upper)||lower<0||lower>rate||upper<rate)return fallback();
    auto score=[&](Setting x,bool require_feasible) {
        auto p=table.predict(x.kind,false,x.notify,size,effective_batch(x,rate),x.wait_us,rate,upper);
        if(!p||(require_feasible&&!p->feasible))return infinity;
        const double k=correction_[static_cast<unsigned>(x.kind)-1];
        double latency=p->latency_us*k;
        double width=0,read_cost=0;
        if(uncertain) {
            auto high=table.predict(x.kind,false,x.notify,size,effective_batch(x,rate),x.wait_us,upper,upper);
            if(!high)return infinity;
            width=std::max(0.0,(high->latency_us-p->latency_us)*k);
        }
        if(options.read_group_us[0]>0) {
            const unsigned index=x.depth==8?3:x.depth==4?2:x.depth==2?1:0;
            // Until a depth is sampled, extrapolate sublinear group time from depth one.
            const double measured=options.read_group_us[index];
            const double group=measured>0?measured:options.read_group_us[0]*std::sqrt(double(x.depth));
            read_cost=group*size/(16384.0*x.depth);
            if(require_feasible&&upper*read_cost/1e6>=.85)return infinity;
            latency+=group;
        }
        const double calls=p->calls_per_message+p->notifications_per_message;
        const double ref_calls=(ref->calls_per_flush+ref->notifications_per_flush)/ref->reference_batch;
        const double excess=deadline_us?std::clamp((latency-deadline_us)/std::max(1.0,double(deadline_us)),0.0,1.0):0;
        const double transition=x.kind==current.kind?0:gate.estimate(current.kind,x.kind);
        const auto& scale=options.weight_scales;
        return scale[0]*.35*latency/latency_unit+scale[1]*.10*calls/std::max(.01,ref_calls)
            +scale[2]*.15*(p->cpu_us+read_cost)/std::max(.1,ref->cpu_us_per_message)+scale[3]*.05*p->memory_bytes/ref->memory_bytes
            +scale[6]*.20*width/latency_unit+scale[4]*.25*excess+scale[5]*.10*transition/(std::max(1.0,rate*camo_horizon_s)*latency_unit);
    };
    Candidate best,local;
    auto current_score=score(current,false);
    if(!std::isfinite(current_score))return fallback();
    // A6 no-hysteresis: no 5 percent improvement margin and no 3-window streak.
    const double margin=options.hysteresis?.95:1.0;
    const unsigned streak_needed=options.hysteresis?3u:1u;
    for(auto kind:kinds)for(unsigned batch:{1u,2u,4u,8u,16u,32u,64u,128u}) {
        // A5 no-migration: only settings on the current transport are candidates.
        if(!options.allow_migration&&kind!=current.kind)continue;
        if(batch>batch_cap||batch*(size+protocol::header_size)>65536)continue;
        for(unsigned wait:{0u,50u,100u,250u,500u,1000u,2000u}) {
            if(wait>wait_cap||(deadline_us&&wait*2>deadline_us)||(batch==1&&wait))continue;
            for(auto n:{notify,transport::Notify::per_batch,transport::Notify::per_message,transport::Notify::grouped}) {
                if((kind!=Kind::shm||!options.extended)&&n!=notify)continue;
                if(kind==Kind::shm&&options.fixed_notify&&n!=transport::Notify::per_batch)continue;
                for(unsigned depth:{1u,2u,4u,8u}) {
                    if(depth>options.max_depth||(depth>1&&!options.read_group_us[0]))continue;
                    Setting x{kind,batch,wait,n,depth};
                    ++decision.evaluations;
                    const auto j=score(x,true);
                    if(j<best.score)best={x,j};
                    if(kind==current.kind&&j<local.score)local={x,j};
                }
            }
        }
    }
    if(!std::isfinite(best.score))return fallback();
    const bool gain=best.score<margin*current_score;
    if(!gain){reset();gate.warmup();return decision;}
    if(pending_!=best.setting){pending_=best.setting;gate.restart_candidate();}
    if(local_pending_!=local.setting){local_pending_=local.setting;local_streak_=0;}
    if(local.score<margin*current_score)++local_streak_;
    else local_streak_=0;
    if(best.setting.kind!=current.kind) {
        // Only the optimizer's winning destination is eligible. Keep CAMO's
        // independent three-observation admission rule aligned with this streak.
        TransportCosts costs{};std::array<bool,3> eligible{};
        const auto from=static_cast<unsigned>(current.kind)-1,to=static_cast<unsigned>(best.setting.kind)-1;
        costs[from]=current_score*latency_unit;costs[to]=best.score*latency_unit;
        eligible[to]=true;
        auto approved=gate.observe(now_us,current.kind,lower,costs,true,eligible);
        if(approved.target){decision.migration=best.setting;reset();return decision;}
    } else gate.warmup();
    if(local_streak_>=streak_needed&&local.score<margin*current_score)decision.local=local.setting;
    return decision;
}
}
