#include "test_framework.hpp"
#include "kernivex/runtime/benchmark.hpp"
#include "kernivex/optimization/threshold.hpp"
#include <cstdio>
using namespace kernivex;
namespace {
template<class T>T take(core::Result<T> r){if(!r)throw testing::TestFailure(r.error().to_string());return std::move(r).value();}
runtime::BenchConfig config(transport::Kind from) {
    runtime::BenchConfig c;c.mode=runtime::Mode::threshold_migration;c.kind=from;c.batch=1;
    c.measurement.messages=120;c.measurement.timeout_s=30;c.test_migration_every=60;return c;
}
void verify(const runtime::BenchConfig& c,const runtime::BenchResult& r) {
    runtime::Digest expected;
    workload::Generator g(c.workload,c.seed,c.size);
    std::vector<std::uint8_t> payload;
    std::uint64_t bytes=0;
    for(std::uint64_t n=1;n<=c.measurement.messages;++n){
        payload.resize(g.next().bytes);
        for(std::size_t k=0;k<payload.size();++k)payload[k]=static_cast<std::uint8_t>(c.seed+n*17+k*31);
        expected.add(n,payload);bytes+=payload.size();
    }
    KX_CHECK(r.consumer.count==expected.count&&r.consumer.checksum==expected.checksum&&r.consumer.payload_bytes==bytes);
    KX_CHECK(r.consumer.latency.count==expected.count);
    KX_CHECK(r.producer.buffer_peak<=memory::Budget::default_limit&&r.consumer.process.buffer_peak<=memory::Budget::default_limit);
    // M08 counter contract: TCP send/recv attempts returning WSAEWOULDBLOCK
    // count as submissions but not successful completions. They do not
    // leave an outstanding overlapped operation, and each retry must wait.
    // Pipe/SHM-only runs still require exact equality.
    const bool may_use_tcp=c.kind==transport::Kind::socket||
        (c.test_migration_target&&*c.test_migration_target==transport::Kind::socket)||
        (c.test_migration_every&&!c.test_migration_target);
    auto verify_counters=[&](const transport::Stats& stats,const char* owner) {
        std::printf("M13 %s attempts=%llu completions=%llu waits=%llu\n",owner,
            static_cast<unsigned long long>(stats.submissions),
            static_cast<unsigned long long>(stats.completions),
            static_cast<unsigned long long>(stats.wait_calls));
        KX_CHECK(stats.completions>0&&stats.completions<=stats.submissions);
        const auto unsuccessful=stats.submissions-stats.completions;
        if(!may_use_tcp) KX_CHECK(unsuccessful==0);
        else {
            // A successful run has at least one readiness wait per
            // would-block attempt. The gap must not exceed either the
            // measured wait count or the number of stream API attempts.
            KX_CHECK(unsuccessful<=stats.wait_calls);
            KX_CHECK(unsuccessful<=stats.read_calls+stats.write_calls);
        }
    };
    verify_counters(r.producer_counters,"producer");
    verify_counters(r.consumer.counters,"consumer");
}
void pair(transport::Kind from,transport::Kind to){
    auto c=config(from);c.seed=static_cast<std::uint64_t>(from)*37+static_cast<std::uint64_t>(to);
    c.test_migration_target=to;c.test_migration_every=25+static_cast<std::uint32_t>(c.seed%55);
    auto r=take(runtime::run_benchmark(c));verify(c,r);
    KX_CHECK(r.migration.count==1&&r.migration.rollbacks==0&&r.migration.final_kind==to&&r.migration.pause_ns>0);
    std::printf("M13 %s -> %s: %llu records; pause %.3f us\n",transport::name(from),transport::name(to),
        static_cast<unsigned long long>(r.consumer.count),static_cast<double>(r.migration.pause_ns)/1000);
}
}
KX_TEST(m13_pipe_to_socket){pair(transport::Kind::pipe,transport::Kind::socket);}
KX_TEST(m13_pipe_to_shm){pair(transport::Kind::pipe,transport::Kind::shm);}
KX_TEST(m13_socket_to_pipe){pair(transport::Kind::socket,transport::Kind::pipe);}
KX_TEST(m13_socket_to_shm){pair(transport::Kind::socket,transport::Kind::shm);}
KX_TEST(m13_shm_to_pipe){pair(transport::Kind::shm,transport::Kind::pipe);}
KX_TEST(m13_shm_to_socket){pair(transport::Kind::shm,transport::Kind::socket);}
KX_TEST(m13_rollback_precommit){
    for(auto fault:{runtime::MigrationFault::before_prepare,runtime::MigrationFault::reject_prepare,
        runtime::MigrationFault::after_prepare,runtime::MigrationFault::after_drain}) {
        auto c=config(transport::Kind::pipe);c.test_migration_target=transport::Kind::shm;c.test_migration_fault=fault;
        auto r=take(runtime::run_benchmark(c));verify(c,r);
        KX_CHECK(r.migration.count==0&&r.migration.rollbacks==1&&r.migration.final_kind==c.kind);
    }
    // Rollback before commit then successful retry with the same epoch number.
    auto c=config(transport::Kind::socket);c.test_migration_target=transport::Kind::pipe;
    c.test_migration_every=40;c.test_migration_fault=runtime::MigrationFault::after_drain;
    auto r=take(runtime::run_benchmark(c));verify(c,r);KX_CHECK(r.migration.count==1&&r.migration.rollbacks==1);
}
KX_TEST(m13_commit_ack_loss){
    auto c=config(transport::Kind::pipe);c.test_migration_target=transport::Kind::shm;
    c.test_migration_fault=runtime::MigrationFault::drop_commit_ack;
    auto start=std::chrono::steady_clock::now();auto r=runtime::run_benchmark(c);
    KX_CHECK(!r&&r.error().exit_code()==exit_code::kMigrationAmbiguous);
    KX_CHECK(std::chrono::steady_clock::now()-start<std::chrono::seconds(10));
    // Observe the actual child exit code with a direct session, before its
    // RAII owner can terminate it. A missing ACK must not resume either stream.
    memory::Budget budget;auto deadline=process::after(std::chrono::seconds(10));
    auto exe=take(process::sibling_executable(L"kernivex_consumer.exe"));
    auto session=take(process::ProducerSession::start(exe,budget,deadline));
    runtime::MeasurementConfig m;m.migration=true;m.messages=2;
    auto data=take(runtime::begin_data(*session,transport::Kind::pipe,budget,deadline,transport::default_slots,&m));
    runtime::EpochCounters counters;counters.baseline=data->stats();
    auto result=runtime::migrate_producer(*session,data,budget,counters,transport::Kind::shm,0,
        transport::Notify::sleep_flag,deadline,runtime::MigrationFault::drop_commit_ack);
    KX_CHECK(!result&&result.error().exit_code()==exit_code::kMigrationAmbiguous);
    KX_CHECK(::WaitForSingleObject(session->child_handle(),2000)==WAIT_OBJECT_0);
    DWORD code=0;KX_CHECK(::GetExitCodeProcess(session->child_handle(),&code)&&code==6);
}
KX_TEST(m13_slow_consumer_budget){
    auto c=config(transport::Kind::shm);c.test_migration_target=transport::Kind::pipe;
    c.measurement.messages=1800;c.measurement.consumer_delay_us=1000;c.test_migration_every=600;
    auto r=take(runtime::run_benchmark(c));verify(c,r);
    KX_CHECK(r.migration.count==1&&r.migration.rollbacks==0&&r.migration.final_kind==transport::Kind::pipe&&r.queue_backpressure_events>0);
}
KX_TEST(m13_hundred_migrations){
    auto c=config(transport::Kind::pipe);c.measurement.messages=201;c.test_migration_every=2;
    // Warm runtime libraries before sampling the same-process handle baseline.
    auto warm=config(transport::Kind::pipe);warm.test_migration_every=0;(void)take(runtime::run_benchmark(warm));
    DWORD before=0,after=0;KX_CHECK(::GetProcessHandleCount(::GetCurrentProcess(),&before));
    auto r=take(runtime::run_benchmark(c));verify(c,r);
    KX_CHECK(r.migration.count==100&&r.migration.rollbacks==0);
    KX_CHECK(::GetProcessHandleCount(::GetCurrentProcess(),&after));
    // OS/library lazy initialization can retain a small number of handles;
    // test for accumulation proportional to the hundred migrations.
    KX_CHECK(after<=before+4);
    std::printf("M13 migrations=%llu; parent handle count before=%lu after=%lu\n",
        static_cast<unsigned long long>(r.migration.count),static_cast<unsigned long>(before),static_cast<unsigned long>(after));
}
KX_TEST(m13_threshold_and_wire){
    using transport::Kind;optimization::Threshold t(Kind::pipe);
    KX_CHECK(!t.observe(Kind::pipe,1500,50000)); // equality is not > high
    KX_CHECK(!t.observe(Kind::pipe,2000,50000));KX_CHECK(!t.observe(Kind::pipe,2000,50000));
    KX_CHECK(!t.observe(Kind::pipe,1000,50000)); // breaks streak
    KX_CHECK(!t.observe(Kind::pipe,2000,50000));KX_CHECK(!t.observe(Kind::pipe,2000,50000));
    KX_CHECK(t.observe(Kind::pipe,2000,50000)==Kind::shm);
    KX_CHECK(!t.observe(Kind::shm,100,50000));KX_CHECK(!t.observe(Kind::shm,100,50000));
    KX_CHECK(t.observe(Kind::shm,100,50000)==Kind::pipe);
    optimization::Threshold shm(Kind::shm);for(int i=0;i<10;++i)KX_CHECK(!shm.observe(Kind::shm,100,50000));
    runtime::MeasurementConfig m;m.migration=true;auto b=take(runtime::encode_measured_offer({Kind::pipe,0,0},m));
    KX_CHECK(b[12]==4&&take(runtime::decode_measured_config(b))==m);
    m.iocp=true;KX_CHECK(!runtime::encode_measured_offer({Kind::pipe,0,0},m));
    b[12]=3;KX_CHECK(!runtime::decode_measured_config(b));
    std::array<std::uint8_t,protocol::header_size> marker{};
    KX_CHECK(protocol::encode(protocol::Channel::data,{protocol::Type::migration_mark,1,10,0},{},marker));
    KX_CHECK(protocol::decode(protocol::Channel::data,marker)&&!protocol::decode(protocol::Channel::control,marker));
}
