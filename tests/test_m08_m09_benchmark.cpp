#include "test_framework.hpp"
#include "kernivex/runtime/benchmark.hpp"
#include <algorithm>
#include <vector>
#include <limits>
using namespace kernivex;
namespace {
template<class T> T take(core::Result<T> r) {
    if(!r) throw testing::TestFailure(r.error().to_string());
    return std::move(r).value();
}
void check_result(const runtime::BenchConfig& c,const runtime::BenchResult& r) {
    KX_CHECK(r.consumer.count==c.measurement.messages);
    KX_CHECK(r.consumer.latency.count==c.measurement.messages);
    KX_CHECK(r.offer_lag.count==c.measurement.messages);
    KX_CHECK(r.consumer.latency.p50<=r.consumer.latency.p95);
    KX_CHECK(r.consumer.latency.p95<=r.consumer.latency.p99);
    KX_CHECK(r.consumer.latency.p99<=r.consumer.latency.max);
    KX_CHECK(r.consumer.deadline_misses<=c.measurement.messages);
    KX_CHECK(r.elapsed_ns>0 && r.batches>0 && r.batches<=c.measurement.messages);
    KX_CHECK(r.largest_batch>=1&&r.largest_batch<=c.batch);
    KX_CHECK(r.largest_batch_bytes<=runtime::batch_byte_cap);
    KX_CHECK(r.producer.buffer_peak<=memory::Budget::default_limit);
    KX_CHECK(r.consumer.process.buffer_peak<=memory::Budget::default_limit);
    KX_CHECK(r.producer.private_peak>0&&r.consumer.process.private_peak>0);
    KX_CHECK(r.producer.handles_peak>0&&r.consumer.process.handles_peak>0);
    KX_CHECK(r.producer_counters.submissions>0&&r.consumer.counters.submissions>0);
    KX_CHECK(r.producer_counters.completions<=r.producer_counters.submissions);
    KX_CHECK(r.consumer.counters.completions<=r.consumer.counters.submissions);
    // Reconstruct the deterministic offered sequence independently of runtime.
    workload::Generator g(c.workload,c.seed,c.size);
    std::vector<std::uint8_t> bytes(protocol::max_payload);
    runtime::Digest expected;
    std::uint64_t payload_bytes=0;
    for(std::uint64_t i=1;i<=c.measurement.messages;++i) {
        auto a=g.next(); auto p=std::span(bytes).first(a.bytes);
        for(std::size_t j=0;j<p.size();++j) p[j]=static_cast<std::uint8_t>(c.seed+i*17+j*31);
        expected.add(i,p);payload_bytes+=p.size();
    }
    KX_CHECK(expected.checksum==r.consumer.checksum&&payload_bytes==r.consumer.payload_bytes);
    if(c.mode==runtime::Mode::static_one) KX_CHECK(r.batches==c.measurement.messages&&r.largest_batch==1);
    if(c.kind==transport::Kind::shm) {
        KX_CHECK(r.producer_counters.submissions==c.measurement.messages+1);
        KX_CHECK(r.consumer.counters.submissions==c.measurement.messages+1);
    }
}
void matrix(transport::Kind k) {
    for(auto w:{workload::Kind::steady,workload::Kind::bursty,workload::Kind::mixed,workload::Kind::alternating,workload::Kind::deadline,workload::Kind::slow_consumer}) {
        runtime::BenchConfig c; c.kind=k;c.workload=w;c.size=512;c.measurement.messages=256;c.measurement.timeout_s=20;
        if(w==workload::Kind::slow_consumer) {c.measurement.consumer_delay_us=50;c.measurement.deadline_us=1;}
        auto r=take(runtime::run_benchmark(c));check_result(c,r);
        if(w==workload::Kind::slow_consumer) KX_CHECK(r.consumer.deadline_misses==c.measurement.messages);
    }
}
}
KX_TEST(m08_histogram_quantiles_and_bounds) {
    telemetry::Histogram h;
    KX_CHECK(h.summary().count==0);
    std::vector<std::uint64_t> samples;
    for(std::uint64_t i=0;i<10000;++i) {auto x=i*i*17; samples.push_back(x);KX_CHECK(h.add(x));}
    auto s=h.summary();KX_CHECK(s.count==samples.size()&&s.max==samples.back());
    auto within=[&](unsigned percent,std::uint64_t actual) {
        const auto expected=samples[(samples.size()*percent+99)/100-1];
        KX_CHECK(actual>=expected&&actual<=expected+expected/100+1);
    };
    within(50,s.p50);within(95,s.p95);within(99,s.p99);
    telemetry::Histogram large;KX_CHECK(large.add(3'600'000'000'000ull));
    KX_CHECK(large.summary().p99==3'600'000'000'000ull);
    KX_CHECK(!large.add((std::numeric_limits<std::uint64_t>::max)()));
}
KX_TEST(m08_workloads_seed_and_bounds) {
    for(auto k:{workload::Kind::steady,workload::Kind::bursty,workload::Kind::mixed,workload::Kind::alternating,workload::Kind::deadline,workload::Kind::slow_consumer}) {
        workload::Generator a(k,19,1024),b(k,19,1024),c(k,20,1024);
        std::int64_t last=0; bool differs=false;
        bool low=false,high=false;
        for(int i=0;i<60000;++i) {
            auto x=a.next();KX_CHECK(x==b.next());if(x!=c.next()) differs=true;
            KX_CHECK(x.offset_ns>last);last=x.offset_ns;
            KX_CHECK(x.bytes>0&&x.bytes<=1024);
            if(k==workload::Kind::alternating) {
                bool high_phase=(x.offset_ns/1'000'000'000)%2!=0;
                KX_CHECK(x.bytes==(high_phase?1024u:64u));
                low|=!high_phase;high|=high_phase;
            }
            if(k==workload::Kind::mixed) KX_CHECK(x.bytes==64||x.bytes==512||x.bytes==1024);
        }
        KX_CHECK(differs);
        if(k==workload::Kind::alternating) KX_CHECK(low&&high);
        if(k==workload::Kind::steady) KX_CHECK(last>2'800'000'000ll&&last<3'200'000'000ll);
    }
    workload::Generator small(workload::Kind::mixed,1,17);
    for(int i=0;i<1000;++i) KX_CHECK(small.next().bytes==17);
}
KX_TEST(m08_measurement_wire_validation) {
    runtime::MeasurementConfig c{100,1000,50,120};
    auto offer=take(runtime::encode_measured_offer({transport::Kind::shm,0,64},c));
    KX_CHECK(take(runtime::decode_measured_config(offer))==c);
    KX_CHECK(!runtime::decode_measured_config(std::span(offer).first(51)));
    offer[12]=99;KX_CHECK(!runtime::decode_measured_config(offer));
    runtime::MeasurementReport r;
    r.count=100;r.checksum=234;r.payload_bytes=200;r.deadline_misses=5;
    r.latency={100,500,600,800,1000};r.process={1,2,3,4,5};r.counters.submissions=105;r.counters.completions=104;
    auto bytes=runtime::encode_measurement(r);KX_CHECK(take(runtime::decode_measurement(bytes))==r);
    KX_CHECK(!runtime::decode_measurement(std::span(bytes).first(231)));
    r.latency.p99=5000;KX_CHECK(!runtime::decode_measurement(runtime::encode_measurement(r)));
    KX_CHECK(runtime::decode_peer_error(std::array<std::uint8_t,1>{3}).exit_code()==exit_code::kIntegrityFailure);
}
KX_TEST(m08_scoped_counter_delta) {
    transport::Stats b,a;b.submissions=1;b.read_calls=1;b.wait_calls=2;
    a=b;a.submissions+=4;a.read_calls+=1;a.write_calls+=3;a.notifications+=2;a.wait_calls+=1;a.peer_checks+=3;
    auto d=runtime::counter_delta(a,b);
    KX_CHECK(d.submissions==4&&d.read_calls==1&&d.write_calls==3&&d.notifications==2&&d.wait_calls==1&&d.peer_checks==3);
    KX_CHECK(d.api_calls()==10);
}
KX_TEST(m08_bench_pipe_workloads) {matrix(transport::Kind::pipe);}
KX_TEST(m08_bench_socket_workloads) {matrix(transport::Kind::socket);}
KX_TEST(m08_bench_shm_workloads) {matrix(transport::Kind::shm);}
KX_TEST(m09_fixed_batch_limits) {
    runtime::BenchConfig c;c.mode=runtime::Mode::fixed;c.batch=128;c.max_wait_us=100000;c.size=16344;
    c.kind=transport::Kind::pipe;c.measurement.messages=128;c.measurement.timeout_s=20;
    auto r=take(runtime::run_benchmark(c));check_result(c,r);
    KX_CHECK(r.largest_batch<=4&&r.largest_batch>1&&r.batches<c.measurement.messages);
}
KX_TEST(m09_queue_adaptive_backpressure) {
    runtime::BenchConfig c;c.mode=runtime::Mode::queue_adaptive;c.batch=128;c.max_wait_us=0;c.size=128;
    c.kind=transport::Kind::shm;c.workload=workload::Kind::bursty;c.measurement.messages=1500;
    c.measurement.timeout_s=20;c.measurement.consumer_delay_us=200;
    auto r=take(runtime::run_benchmark(c));check_result(c,r);
    KX_CHECK(r.largest_batch>1&&r.batches<c.measurement.messages);
}
KX_TEST(m09_real_notification_modes) {
    for(auto n:{transport::Notify::per_message,transport::Notify::per_batch,transport::Notify::sleep_flag,transport::Notify::grouped}) {
        runtime::BenchConfig c;c.mode=runtime::Mode::fixed;c.batch=128;c.max_wait_us=5000;c.size=128;
        c.kind=transport::Kind::shm;c.notify=n;c.measurement.messages=1024;c.measurement.timeout_s=20;
        auto r=take(runtime::run_benchmark(c));check_result(c,r);
        // per-message counts data+EOS publications plus explicit finish wakeup.
        if(n==transport::Notify::per_message) KX_CHECK(r.producer_counters.notifications==c.measurement.messages+2);
        if(n==transport::Notify::per_batch) KX_CHECK(r.producer_counters.notifications<c.measurement.messages+2);
    }
}
