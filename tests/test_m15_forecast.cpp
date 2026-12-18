#include "test_framework.hpp"
#include "kernivex/optimization/forecast.hpp"
#include "kernivex/optimization/calibration.hpp"
#include "kernivex/runtime/benchmark.hpp"
#include "kernivex/telemetry/capabilities.hpp"
#include "kernivex/build_info.hpp"
#include <limits>
#include <sstream>
#include <fstream>
#include <cmath>
using namespace kernivex;
using namespace kernivex::optimization;
using transport::Kind;
namespace {
std::string fixture(std::string build="test",std::string compiler="MSVC test",std::string config="Release",unsigned processors=8) {
    std::ostringstream s;
    s<<"{\"schema\":\"kernivex.calibration.v1\",\"windows_build\":\""<<build
     <<"\",\"compiler\":\""<<compiler<<"\",\"build_type\":\""<<config
     <<"\",\"logical_processors\":"<<processors<<",\"seeds\":[1000],\"profiles\":[";
    for(auto kind:{"pipe","socket","shm"}) {
        if(std::string_view(kind)!="pipe")s<<",";
        s<<"{\"transport\":\""<<kind<<"\",\"exec\":\"sync\",\"notify\":\""
         <<(std::string_view(kind)=="shm"?"sleep-flag":"kernel")
         <<"\",\"size\":16344,\"fixed_us\":"<<(std::string_view(kind)=="shm"?2:20)
         <<",\"byte_us\":0.001,\"cpu_us_per_message\":1,\"calls_per_flush\":2,"
           "\"notifications_per_flush\":1,\"memory_bytes\":1048576,\"p99_us\":100,"
           "\"reference_batch\":8,\"measured_rate\":20000,\"samples\":2}";
    }
    s<<"]}";return s.str();
}
}
KX_TEST(m15_horizon_warmup_coverage) {
    Forecaster f;
    for(unsigned i=1;i<=40;++i) {
        auto v=f.observe(20000,256);KX_CHECK(v);
        KX_CHECK(v->ready==(i>=18));KX_CHECK(v->rate==20000&&v->mean_size==256);
        KX_CHECK(f.stats().errors==(i>10?i-10:0));
        KX_CHECK(f.stats().coverage_samples==(i>=28?i-27:0));
    }
    KX_CHECK(f.stats().coverage_hits==13&&f.stats().mean_absolute_error==0);
    KX_CHECK(!f.observe(-1,256)&&!f.observe(20000,0));
    KX_CHECK(!f.observe(std::numeric_limits<double>::quiet_NaN(),256));
    KX_CHECK(f.stats().invalid==3&&f.stats().observations==40);
}
KX_TEST(m15_forecast_causality_shift) {
    Forecaster a,b;
    for(unsigned i=0;i<50;++i)KX_CHECK(a.observe(1000,64)==b.observe(1000,64));
    const auto one=a.observe(50000,256);const auto two=a.observe(50000,256);
    KX_CHECK(one&&two&&a.stats().shifts==1&&two->rate==50000);
    KX_CHECK(two->lower<=two->rate&&two->upper>=two->rate&&two->error_q90>0);
    const auto unchanged=b.observe(1000,64);
    KX_CHECK(unchanged&&unchanged->rate==1000&&b.stats().shifts==0);
    Forecaster ramp;
    for(unsigned i=1;i<=80;++i)KX_CHECK(ramp.observe(1000+100*i,256));
    auto r=ramp.observe(9100,256);KX_CHECK(r&&r->ready&&std::abs(r->rate-10100)<500);
    // Detect a future step only when its observations actually arrive.
    for(unsigned i=0;i<100;++i)KX_CHECK(a.observe(50000,256));
    KX_CHECK(a.stats().coverage_hits<=a.stats().coverage_samples);
}
KX_TEST(m15_calibration_schema) {
    auto json=fixture();auto t=parse_calibration(json);KX_CHECK(t&&t.value().profiles.size()==3);
    auto wrong=json;wrong.replace(wrong.find("1000]"),4,"1");KX_CHECK(!parse_calibration(wrong));
    wrong=json;wrong.replace(wrong.find("fixed_us"),8,"missing_");KX_CHECK(!parse_calibration(wrong));
    wrong=json;wrong.replace(wrong.find("\"socket\""),8,"\"pipe\"");KX_CHECK(!parse_calibration(wrong));
    KX_CHECK(!parse_calibration(json+" garbage")&&!parse_calibration(json.substr(0,json.size()-1)));
    KX_CHECK(!parse_calibration("{\"schema\":\"a\",\"schema\":\"b\"}"));
}
KX_TEST(m15_model_and_eligibility) {
    auto t=parse_calibration(fixture());KX_CHECK(t);
    auto p=t.value().predict(Kind::pipe,false,transport::Notify::sleep_flag,256,8,500,10000,20000);
    auto s=t.value().predict(Kind::shm,false,transport::Notify::sleep_flag,256,8,500,10000,20000);
    KX_CHECK(p&&s&&p->feasible&&s->feasible&&s->message_cost()<p->message_cost());
    KX_CHECK(!t.value().predict(Kind::pipe,true,transport::Notify::sleep_flag,256,8,500,10000,20000));
    auto overloaded=t.value().predict(Kind::pipe,false,transport::Notify::sleep_flag,16344,1,500,1000000,1000000);
    KX_CHECK(overloaded&&!overloaded->feasible);
    Camo c;
    for(unsigned i=1;i<=3;++i)KX_CHECK(!c.observe(i*50000,Kind::pipe,50000,{100,90,1},true,{true,false,false}).target);
    KX_CHECK(c.stats().insufficient==3&&c.stats().approvals==0);
}
KX_TEST(m15_live_calibrated_camo) {
    // Synthetic fixture exercises wiring only. Never an empirical calibration.
    auto path=std::filesystem::temp_directory_path()/("kernivex-m15-"+std::to_string(::GetCurrentProcessId())+".json");
    struct Cleanup {std::filesystem::path path;~Cleanup(){std::error_code ec;std::filesystem::remove(path,ec);}} cleanup{path};
    auto sys=telemetry::collect_system_info();
    std::ofstream out(path,std::ios::binary);
    out<<fixture(sys.windows_build,std::string(build_info::kCompilerId)+" "+build_info::kCompilerVersion,build_info::kBuildType,sys.logical_processors);
    out.close();KX_CHECK(out.good());
    runtime::BenchConfig c;c.mode=runtime::Mode::camo;c.kind=Kind::pipe;c.batch=16;c.max_wait_us=500;c.calibration=path;
    c.workload=workload::Kind::alternating;c.measurement.messages=60000;c.measurement.deadline_us=5000;c.measurement.timeout_s=45;
    auto r=runtime::run_benchmark(c);KX_CHECK_MSG(r.ok(),r.error().to_string());
    const auto& v=r.value();
    KX_CHECK(v.calibrated&&v.consumer.count==60000&&v.send_wall_ns>0&&v.forecast&&v.forecast->ready);
    KX_CHECK(v.forecast_stats.observations>=18&&v.forecast_stats.errors==v.forecast_stats.observations-10);
    KX_CHECK(v.camo.commits==v.migration.count&&v.camo.rollbacks==v.migration.rollbacks);
    auto json=runtime::bench_json(c,v);KX_CHECK(json.find("calibrated-m15")!=std::string::npos&&json.find("send_wall_ns")!=std::string::npos);
}

#include "kernivex/optimization/jaco.hpp"
KX_TEST(m16_joint_bounds_and_warmup) {
    auto table=parse_calibration(fixture()); KX_CHECK(table);
    JointPolicy policy; Camo gate;
    Setting current{Kind::pipe,1,0};
    auto invalid=policy.choose(table.value(),gate,current,16,500,5000,0,256,50000);
    KX_CHECK(invalid.fallback&&!invalid.migration&&invalid.local==current);
    for(unsigned i=1;i<=6;++i) {
        auto d=policy.choose(table.value(),gate,current,16,500,5000,20000,256,50000*(i+1));
        KX_CHECK(d.evaluations>0&&d.evaluations<=168);
        KX_CHECK(d.local.batch<=16&&d.local.wait_us<=500);
        if(i<3)KX_CHECK(d.local==current&&!d.migration);
        current=d.local;
        if(d.migration) {
            KX_CHECK(i>=3&&d.migration->kind!=current.kind);
            KX_CHECK(gate.record_outcome(50000*(i+1)+1,true,50,2,0));
            current=*d.migration;
        }
        policy.expect_interval(table.value(),current,20000,256);
        policy.observe_latency(800);policy.observe_latency(1000);
    }
    KX_CHECK(policy.correction_samples()==6);
}
namespace {
void m16_live(runtime::Mode mode) {
    auto path=std::filesystem::temp_directory_path()/("kernivex-m16-"+std::to_string(::GetCurrentProcessId())+".json");
    struct Cleanup {std::filesystem::path p;~Cleanup(){std::error_code ec;std::filesystem::remove(p,ec);}} cleanup{path};
    auto sys=telemetry::collect_system_info();
    std::ofstream out(path);out<<fixture(sys.windows_build,std::string(build_info::kCompilerId)+" "+build_info::kCompilerVersion,build_info::kBuildType,sys.logical_processors);
    out.close();KX_CHECK(out.good());
    runtime::BenchConfig c;c.mode=mode;c.calibration=path;c.batch=16;c.max_wait_us=500;
    c.workload=workload::Kind::alternating;c.measurement.messages=60000;c.measurement.deadline_us=5000;c.measurement.timeout_s=60;
    auto r=runtime::run_benchmark(c);KX_CHECK_MSG(r.ok(),r.error().to_string());
    const auto& v=r.value();KX_CHECK(v.consumer.count==60000&&v.consumer.latency.count==60000&&v.calibrated);
    KX_CHECK(v.forecast&&v.forecast->ready&&v.feedback_ns>0&&v.decisions>0);
    KX_CHECK(v.camo.commits==v.migration.count&&v.camo.rollbacks==v.migration.rollbacks);
    if(mode!=runtime::Mode::independent)KX_CHECK(v.candidate_evaluations>0&&v.correction_samples>0);
}
}
KX_TEST(m16_live_independent){m16_live(runtime::Mode::independent);}
KX_TEST(m16_live_reactive){m16_live(runtime::Mode::jaco);}
KX_TEST(m16_live_predictive){m16_live(runtime::Mode::predictive);}

KX_TEST(m17_uncertainty_feasibility) {
    auto table=parse_calibration(fixture());KX_CHECK(table);
    Setting start{Kind::pipe,1,0};
    JointOptions opt;opt.extended=true;opt.lower_rate=0;opt.upper_rate=1e9;
    JointPolicy robust,point;Camo g1,g2;
    auto rejected=robust.choose(table.value(),g1,start,16,500,5000,20000,256,50000,opt);
    KX_CHECK(rejected.fallback&&!rejected.migration&&rejected.local==start);
    opt.use_uncertainty=false;
    auto nominal=point.choose(table.value(),g2,start,16,500,5000,20000,256,50000,opt);
    KX_CHECK(!nominal.fallback&&nominal.evaluations>0);
}
KX_TEST(m17_file_depth_and_notify_candidates) {
    auto table=parse_calibration(fixture());KX_CHECK(table);
    auto per_batch=table.value().profiles.back();per_batch.notify=transport::Notify::per_batch;
    table.value().profiles.push_back(per_batch);
    Setting current{Kind::shm,1,0,transport::Notify::per_batch,1};
    JointOptions opt;opt.extended=true;opt.fixed_notify=true;opt.max_depth=8;
    opt.lower_rate=0;opt.upper_rate=20000;opt.read_group_us={5000,3000,2000,50};
    JointPolicy policy;Camo gate;
    for(unsigned i=1;i<=3;++i) {
        auto d=policy.choose(table.value(),gate,current,16,500,5000,20000,256,i*50000,opt);
        KX_CHECK(!d.fallback&&!d.migration&&d.evaluations<=1344);
        current=d.local;
    }
    KX_CHECK(current.depth==8&&current.notify==transport::Notify::per_batch);
    opt.max_depth=1;current.depth=1;
    auto lock=policy.choose(table.value(),gate,current,16,500,5000,20000,256,200000,opt);
    KX_CHECK(lock.local.depth==1&&!lock.migration);
}
KX_TEST(m17_live_jaco_x){m16_live(runtime::Mode::jaco_x);}

// ---- Stage B: JACO-X ablations A1 (no-prediction), A5 (no-migration), A6 (no-hysteresis) ----
KX_TEST(stageb_policy_no_migration_never_leaves_transport) {
    auto table=parse_calibration(fixture());KX_CHECK(table);
    JointOptions opt;opt.extended=true;opt.allow_migration=false;opt.lower_rate=0;opt.upper_rate=20000;
    JointPolicy policy;Camo gate;
    Setting current{Kind::pipe,1,0};
    for(unsigned i=1;i<=12;++i) {
        auto d=policy.choose(table.value(),gate,current,16,500,5000,20000,256,50000*(i+1),opt);
        KX_CHECK(!d.migration&&d.local.kind==Kind::pipe);
        current=d.local;
    }
}
KX_TEST(stageb_policy_no_hysteresis_never_slower_to_adapt) {
    auto table=parse_calibration(fixture());KX_CHECK(table);
    auto first_change=[&](bool hysteresis) {
        JointOptions opt;opt.allow_migration=false;opt.hysteresis=hysteresis;
        JointPolicy policy;Camo gate;
        const Setting start{Kind::pipe,1,0};
        for(unsigned i=1;i<=8;++i) {
            auto d=policy.choose(table.value(),gate,start,16,500,5000,20000,256,50000*(i+1),opt);
            KX_CHECK(!d.fallback&&!d.migration);
            if(!(d.local==start))return i;
        }
        return 99u;
    };
    // Without the 5 percent margin and the 3-window streak the policy can only adapt at or before the hysteresis version.
    KX_CHECK(first_change(false)<=first_change(true));
}
namespace {
void stageb_live(const char* ablation) {
    auto path=std::filesystem::temp_directory_path()/("kernivex-stageb-"+std::to_string(::GetCurrentProcessId())+".json");
    struct Cleanup {std::filesystem::path p;~Cleanup(){std::error_code ec;std::filesystem::remove(p,ec);}} cleanup{path};
    auto sys=telemetry::collect_system_info();
    std::ofstream out(path);out<<fixture(sys.windows_build,std::string(build_info::kCompilerId)+" "+build_info::kCompilerVersion,build_info::kBuildType,sys.logical_processors);
    out.close();KX_CHECK(out.good());
    runtime::BenchConfig c;c.mode=runtime::Mode::jaco_x;c.ablation=ablation;c.calibration=path;c.batch=16;c.max_wait_us=500;
    c.workload=workload::Kind::alternating;c.measurement.messages=60000;c.measurement.deadline_us=5000;c.measurement.timeout_s=60;
    auto r=runtime::run_benchmark(c);KX_CHECK_MSG(r.ok(),r.error().to_string());
    const auto& v=r.value();KX_CHECK(v.consumer.count==60000&&v.consumer.latency.count==60000&&v.calibrated);
    KX_CHECK(v.forecast&&v.forecast->ready&&v.feedback_ns>0&&v.decisions>0&&v.candidate_evaluations>0);
    KX_CHECK(v.camo.commits==v.migration.count&&v.camo.rollbacks==v.migration.rollbacks);
    const auto json=runtime::bench_json(c,v);
    KX_CHECK(json.find(std::string("\"ablation\":\"")+ablation+"\"")!=std::string::npos);
    if(std::string_view(ablation)=="no-migration")KX_CHECK(v.migration.count==0&&v.migration.final_kind==transport::Kind::pipe);
    if(std::string_view(ablation)=="no-prediction")KX_CHECK(json.find("\"rate_input\":\"last_observed\"")!=std::string::npos);
}
}
KX_TEST(stageb_live_no_prediction){stageb_live("no-prediction");}
KX_TEST(stageb_live_no_migration){stageb_live("no-migration");}
KX_TEST(stageb_live_no_hysteresis){stageb_live("no-hysteresis");}
