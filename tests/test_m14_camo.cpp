#include "test_framework.hpp"
#include "kernivex/runtime/benchmark.hpp"
#include "kernivex/optimization/camo.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
using namespace kernivex;
using namespace kernivex::optimization;
using transport::Kind;
namespace {
template<class T>T take(core::Result<T> r){if(!r)throw testing::TestFailure(r.error().to_string());return std::move(r).value();}
bool close(double a,double b){return std::abs(a-b)<1e-8;}
void check_stats(const runtime::BenchResult& r){
    const auto& s=r.camo;
    KX_CHECK(s.observations==r.decisions);
    KX_CHECK(s.observations==s.warmup+s.insufficient+s.streak+s.cooldown+s.invalid+s.approvals);
    KX_CHECK(s.approvals==s.commits+s.rollbacks);
    KX_CHECK(s.commits==r.migration.count&&s.rollbacks==r.migration.rollbacks);
    if(s.approvals){
        KX_CHECK(s.last_affected>0&&s.last_observed_cost_us>=0&&s.last_estimate_us>=0);
        KX_CHECK(s.last_approved_benefit_us>s.last_approved_required_us&&s.last_approved_rate_lo>0);
        KX_CHECK(r.migration.pause_ns>0);
    }
}
}
KX_TEST(m14_margin_and_hysteresis){
    Camo c;TransportCosts costs{10,10,5};
    // 5 us/message x 12500 messages/s x 0.5 s = 31250, equality
    // is not greater than the initial 1.25 x 25000 migration cost.
    auto d=c.observe(50000,Kind::pipe,12500,costs);
    KX_CHECK(!d.target&&d.reason==CamoReason::insufficient&&close(d.benefit_us,31250)&&close(d.required_us,31250));
    KX_CHECK(c.observe(100000,Kind::pipe,13000,costs).reason==CamoReason::streak);
    KX_CHECK(c.observe(150000,Kind::pipe,13000,costs).reason==CamoReason::streak);
    KX_CHECK(c.observe(200000,Kind::pipe,1000,costs).reason==CamoReason::insufficient);
    KX_CHECK(c.observe(250000,Kind::pipe,13000,costs).reason==CamoReason::streak);
    // A different best transport starts a new streak.
    TransportCosts socket{10,1,5};
    KX_CHECK(c.observe(300000,Kind::pipe,13000,socket).reason==CamoReason::streak);
    KX_CHECK(c.observe(350000,Kind::pipe,13000,socket).reason==CamoReason::streak);
    KX_CHECK(c.observe(400000,Kind::pipe,13000,socket).target==Kind::socket);
    KX_CHECK(c.observe(450000,Kind::pipe,13000,socket).reason==CamoReason::pending);
    KX_CHECK(c.record_outcome(450000,true,1000,10,500));
}
KX_TEST(m14_cooldown_pair_learning){
    Camo c;TransportCosts costs{100,50,1};
    std::uint64_t now=0;
    for(unsigned i=0;i<4;++i){
        for(int j=0;j<2;++j){now+=50000;KX_CHECK(c.observe(now,Kind::pipe,50000,costs).reason==CamoReason::streak);}
        now+=50000;KX_CHECK(c.observe(now,Kind::pipe,50000,costs).target==Kind::shm);
        const double before=c.estimate(Kind::pipe,Kind::shm);
        ++now;KX_CHECK(c.record_outcome(now,false,1000,10,1000));
        KX_CHECK(close(c.stats().last_observed_cost_us,11000));
        KX_CHECK(close(c.estimate(Kind::pipe,Kind::shm),0.75*before+2750));
        KX_CHECK(close(c.estimate(Kind::shm,Kind::pipe),camo_seed_cost_us));
        auto cooldown=(std::min)(std::uint64_t{4000000}<<i,std::uint64_t{16000000});
        KX_CHECK(c.stats().active_cooldown_us==cooldown);
        ++now;KX_CHECK(c.observe(now,Kind::pipe,50000,costs).reason==CamoReason::cooldown);
        now+=cooldown;
    }
    for(int j=0;j<2;++j){now+=50000;KX_CHECK(c.observe(now,Kind::pipe,50000,costs).reason==CamoReason::streak);}
    now+=50000;KX_CHECK(c.observe(now,Kind::pipe,50000,costs).target==Kind::shm);
    KX_CHECK(c.record_outcome(++now,true,2000,2,500));
    KX_CHECK(c.stats().active_cooldown_us==2000000&&c.stats().rollbacks==4&&c.stats().commits==1);
    KX_CHECK(!c.record_outcome(++now,true,2000,2,500));
}
KX_TEST(m14_causal_rate_and_invalid_inputs){
    ConservativeRate rate;
    KX_CHECK(!rate.observe(1000,50000)); KX_CHECK(!rate.observe(500,50000));
    KX_CHECK(rate.observe(2000,50000)==8000);
    KX_CHECK(rate.observe(2500,50000)==8000);
    KX_CHECK(rate.observe(2500,50000)==32000);
    rate.reset();KX_CHECK(!rate.observe(1,0));KX_CHECK(!rate.observe(0,50000));
    KX_CHECK(!rate.observe(5000,50000));KX_CHECK(rate.observe(5000,50000)==0);
    const auto costs=provisional_costs(40000,256,16);
    KX_CHECK(costs[2]<costs[0]&&costs[0]<costs[1]);
    Camo c;KX_CHECK(c.observe(1,Kind::pipe,0,costs).reason==CamoReason::insufficient);
    KX_CHECK(c.observe(2,Kind::pipe,-1,costs).reason==CamoReason::invalid);
    KX_CHECK(c.observe(3,Kind::pipe,10000,costs,false).reason==CamoReason::invalid);
    KX_CHECK(c.observe(4,Kind::pipe,10000,{1,std::numeric_limits<double>::quiet_NaN(),2}).reason==CamoReason::invalid);
    KX_CHECK(c.observe(1,Kind::pipe,10000,costs).reason==CamoReason::invalid);
    KX_CHECK(!c.record_outcome(100,true,1,1,1));
}
KX_TEST(m14_live_camo_benchmark){
    runtime::BenchConfig c;c.mode=runtime::Mode::camo;c.kind=Kind::pipe;c.batch=16;c.max_wait_us=500;
    c.workload=workload::Kind::alternating;c.measurement.messages=120000;c.measurement.deadline_us=5000;c.measurement.timeout_s=45;
    auto r=take(runtime::run_benchmark(c));check_stats(r);
    KX_CHECK(r.consumer.count==120000&&r.consumer.latency.count==120000&&r.camo.observations>=3);
    KX_CHECK(r.producer.buffer_peak<=memory::Budget::default_limit&&r.consumer.process.buffer_peak<=memory::Budget::default_limit);
    std::printf("M14 observations=%llu approvals=%llu commits=%llu rollbacks=%llu cost_us_equiv=%.3f\n",
        static_cast<unsigned long long>(r.camo.observations),static_cast<unsigned long long>(r.camo.approvals),
        static_cast<unsigned long long>(r.migration.count),static_cast<unsigned long long>(r.migration.rollbacks),r.camo.last_observed_cost_us);
    // Actual policy may stay put if observed benefit is insufficient.
    auto json=runtime::bench_json(c,r);KX_CHECK(json.find("\"camo\"")!=std::string::npos);
}
KX_TEST(m14_live_camo_demo){
    runtime::BenchConfig c;c.mode=runtime::Mode::camo;c.kind=Kind::socket;c.batch=16;c.max_wait_us=500;
    runtime::DemoSource source;source.generated_lines=20000;
    auto r=take(runtime::run_demo(c,source));check_stats(r);
    KX_CHECK(r.logs&&r.logs->lines==20000&&r.consumer.count==20000&&r.logs->bytes==r.consumer.payload_bytes);
}
