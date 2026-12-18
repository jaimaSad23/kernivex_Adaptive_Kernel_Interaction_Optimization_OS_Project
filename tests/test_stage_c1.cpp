#include "test_framework.hpp"
#include "kernivex/runtime/benchmark.hpp"
#include "kernivex/core/platform.hpp"
// Stage C1 (proposal sections 19 and RQ5): performance-regression and application-equivalence tests.
// Count-based checks only: they compare operation counts, never wall-clock times, so they stay stable
// on a loaded laptop.
using namespace kernivex;
using namespace kernivex::runtime;
namespace {
template<class T> T take(core::Result<T> r) {
    if(!r) throw testing::TestFailure(r.error().to_string());
    return std::move(r).value();
}
BenchConfig base(Mode mode,transport::Kind kind,std::uint32_t messages) {
    BenchConfig c;c.mode=mode;c.kind=kind;c.workload=workload::Kind::steady;
    c.measurement.messages=messages;c.measurement.timeout_s=120;
    if(mode==Mode::fixed){c.batch=16;c.max_wait_us=5000;}
    return c;
}
DWORD handle_count() {
    DWORD n=0;
    if(!::GetProcessHandleCount(::GetCurrentProcess(),&n)) throw testing::TestFailure("GetProcessHandleCount failed");
    return n;
}
}
// Regression guard: fixed batching must issue far fewer data-moving calls than one-message-per-call.
KX_TEST(stagec1_batching_reduces_producer_calls) {
    for(const auto kind:{transport::Kind::pipe,transport::Kind::socket}) {
        auto one=take(run_benchmark(base(Mode::static_one,kind,4000)));
        auto batched=take(run_benchmark(base(Mode::fixed,kind,4000)));
        KX_CHECK(one.consumer.count==4000&&batched.consumer.count==4000);
        KX_CHECK(one.producer_counters.submissions>0&&batched.producer_counters.submissions>0);
        KX_CHECK_MSG(batched.producer_counters.submissions*2<=one.producer_counters.submissions,
                     std::string(transport::name(kind))+": batching no longer halves producer submissions");
        KX_CHECK_MSG(batched.producer_counters.api_calls()<=one.producer_counters.api_calls(),
                     std::string(transport::name(kind))+": batching increased total API calls");
    }
}
// Leak guard: repeated complete runs must not accumulate handles in the test process.
KX_TEST(stagec1_repeated_runs_do_not_leak_handles) {
    take(run_benchmark(base(Mode::fixed,transport::Kind::pipe,500))); // warm-up: Winsock, lazy loads
    const DWORD before=handle_count();
    for(int i=0;i<3;++i) take(run_benchmark(base(Mode::fixed,transport::Kind::pipe,500)));
    for(int i=0;i<2;++i) take(run_benchmark(base(Mode::static_one,transport::Kind::socket,500)));
    const DWORD after=handle_count();
    KX_CHECK_MSG(after<=before+4,"handle count grew from "+std::to_string(before)+" to "+std::to_string(after));
}
// RQ5 equivalence: the log-processing result must be identical whichever mechanism carried the data.
KX_TEST(stagec1_demo_result_identical_across_mechanisms) {
    DemoSource source;source.generated_lines=3000;
    auto run=[&](Mode mode,transport::Kind kind){
        auto c=base(mode,kind,0);c.seed=7;
        auto r=take(run_demo(c,source));
        KX_CHECK(r.logs&&r.logs->lines==3000);
        return std::pair{*r.logs,r.consumer.checksum};
    };
    const auto reference=run(Mode::static_one,transport::Kind::pipe);
    for(const auto& [mode,kind]:{std::pair{Mode::static_one,transport::Kind::socket},std::pair{Mode::static_one,transport::Kind::shm},
                                 std::pair{Mode::fixed,transport::Kind::pipe},std::pair{Mode::fixed,transport::Kind::shm}}) {
        const auto other=run(mode,kind);
        KX_CHECK_MSG(other.first==reference.first,std::string("log summary differs for ")+name(mode)+"/"+transport::name(kind));
        KX_CHECK(other.second==reference.second);
    }
}
