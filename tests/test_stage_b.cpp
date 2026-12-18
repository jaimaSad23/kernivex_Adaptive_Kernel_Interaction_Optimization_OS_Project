#include "test_framework.hpp"
#include "kernivex/runtime/benchmark.hpp"
#include "kernivex/runtime/contention.hpp"
// Stage B (proposal section 16): controlled CPU and memory contention.
using namespace kernivex;
using namespace kernivex::runtime;
namespace {
template<class T> T take(core::Result<T> r) {
    if(!r) throw testing::TestFailure(r.error().to_string());
    return std::move(r).value();
}
void under_contention(ContentionKind kind) {
    BenchConfig c;c.mode=Mode::fixed;c.kind=transport::Kind::pipe;c.batch=16;c.max_wait_us=500;
    c.workload=workload::Kind::steady;c.measurement.messages=5000;c.measurement.timeout_s=60;c.contention=kind;
    auto r=take(run_benchmark(c));
    // Contention must never change correctness: every message delivered and measured.
    KX_CHECK(r.consumer.count==5000&&r.consumer.latency.count==5000);
    KX_CHECK(r.contention.kind==kind&&r.contention.threads>=1);
    KX_CHECK((kind==ContentionKind::memory)==(r.contention.mib_per_thread==32));
    const auto json=bench_json(c,r);
    const std::string expected=std::string("\"contention\":{\"kind\":\"")+name(kind)+"\"";
    KX_CHECK_MSG(json.find(expected)!=std::string::npos,json);
}
}
KX_TEST(stageb_contention_helper_lifecycle) {
    auto none=take(ContentionLoad::start(ContentionKind::none,10));
    KX_CHECK(!none);
    KX_CHECK(!ContentionLoad::start(ContentionKind::cpu,0));
    DWORD pid=0;
    {
        auto cpu=take(ContentionLoad::start(ContentionKind::cpu,30));
        KX_CHECK(cpu&&cpu->running());
        KX_CHECK(cpu->info().kind==ContentionKind::cpu&&cpu->info().threads>=1&&cpu->info().mib_per_thread==0);
        pid=cpu->pid();
    }
    // Destroying the object closes the Job object (KILL_ON_JOB_CLOSE): the helper
    // must end long before its own 30 s limit. If it is already gone OpenProcess fails.
    core::UniqueHandle gone(::OpenProcess(SYNCHRONIZE,FALSE,pid));
    if(gone) KX_CHECK(::WaitForSingleObject(gone.get(),5000)==WAIT_OBJECT_0);
    auto memory=take(ContentionLoad::start(ContentionKind::memory,30));
    KX_CHECK(memory&&memory->running());
    KX_CHECK(memory->info().threads>=1&&memory->info().threads<=4&&memory->info().mib_per_thread==32);
}
KX_TEST(stageb_run_under_cpu_contention) { under_contention(ContentionKind::cpu); }
KX_TEST(stageb_run_under_memory_contention) { under_contention(ContentionKind::memory); }
