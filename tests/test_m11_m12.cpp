#include "test_framework.hpp"
#include "kernivex/runtime/benchmark.hpp"
#include "kernivex/optimization/drab.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string_view>
#include <vector>
using namespace kernivex;
using namespace std::chrono_literals;
namespace {
template<class T>T take(core::Result<T> r){if(!r)throw testing::TestFailure(r.error().to_string());return std::move(r).value();}
std::span<const std::uint8_t> bytes(std::string_view s){return {reinterpret_cast<const std::uint8_t*>(s.data()),s.size()};}
void check(core::Result<void> r){if(!r)throw testing::TestFailure(r.error().to_string());}
struct LogFixture {
    std::filesystem::path path;
    explicit LogFixture(std::string_view data) {
        auto id=take(process::new_identity());path=std::filesystem::temp_directory_path()/(L"kernivex-m11-"+process::id_hex(id.id)+L".log");
        auto security=take(process::CurrentUserSecurity::create());auto sa=security.attributes();
        core::UniqueHandle file(::CreateFileW(path.c_str(),GENERIC_WRITE,0,&sa,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY,nullptr));KX_CHECK(file);
        if(!data.empty()){DWORD n=0;KX_CHECK(::WriteFile(file.get(),data.data(),static_cast<DWORD>(data.size()),&n,nullptr));KX_CHECK(n==data.size());}
    }
    ~LogFixture(){(void)::DeleteFileW(path.c_str());}
};
void verify_generated(const runtime::DemoSource& s,const runtime::BenchConfig& c,const runtime::BenchResult& r){
    KX_CHECK(r.logs&&r.logs->lines==s.generated_lines&&!r.file);KX_CHECK(r.consumer.count==s.generated_lines&&r.consumer.latency.count==s.generated_lines);
    runtime::LogSummary summary;runtime::Digest digest;
    for(std::uint64_t i=1;i<=s.generated_lines;++i){auto line=runtime::generated_log(c.seed,i);summary.add(bytes(line));digest.add(i,bytes(line));}
    KX_CHECK(summary==*r.logs&&digest.checksum==r.consumer.checksum&&r.consumer.payload_bytes==summary.bytes);
    KX_CHECK(r.producer.buffer_peak<=memory::Budget::default_limit&&r.consumer.process.buffer_peak<=memory::Budget::default_limit);
}
}
KX_TEST(m11_log_parse_and_wire){
    runtime::LogSummary s;
    s.add(bytes("INFO status=200 latency_us=42\r\n"));s.add(bytes("ERROR status=500 latency_us=100\n"));
    s.add(bytes("WARN status=404 latency_us=0"));s.add(bytes("unknown status=999 latency_us=-1\n"));
    s.add(bytes("DEBUG status=200 status=201 latency_us=2 latency_us=3\n"));
    KX_CHECK(s.lines==5&&s.severity[0]==1&&s.severity[1]==1&&s.severity[2]==1&&s.severity[3]==1&&s.severity[4]==1);
    KX_CHECK(s.status[100]==1&&s.status[400]==1&&s.status[304]==1&&s.status[500]==2);
    KX_CHECK(s.latency_count==3&&s.latency_sum_us==142&&s.latency_max_us==100);
    auto wire=runtime::encode_log_summary(s);KX_CHECK(take(runtime::decode_log_summary(wire))==s);
    wire[0]=2;KX_CHECK(!runtime::decode_log_summary(wire));wire[0]=1;wire.back()=255;KX_CHECK(!runtime::decode_log_summary(wire));
    KX_CHECK(!runtime::decode_log_summary(std::span(wire).first(wire.size()-1)));
}
KX_TEST(m11_log_split_across_chunks){
    const std::string text="INFO status=200\r\n\nWARN status=404\nERROR status=500";
    for(std::size_t split=0;split<=text.size();++split){runtime::LogSplitter s;std::vector<std::string> lines;
        auto emit=[&](std::span<const std::uint8_t> p)->core::Result<void>{lines.emplace_back(reinterpret_cast<const char*>(p.data()),p.size());return {};};
        check(s.feed(bytes(text).first(split),emit));check(s.feed(bytes(text).subspan(split),emit));check(s.finish(emit));
        KX_CHECK(lines.size()==4&&lines[0]=="INFO status=200\r\n"&&lines[1]=="\n"&&lines[2]=="WARN status=404\n"&&lines[3]=="ERROR status=500");
    }
    runtime::LogSplitter s;std::string exact(protocol::max_payload,'x');exact.back()='\n';std::size_t emitted=0;
    auto emit=[&](std::span<const std::uint8_t> p)->core::Result<void>{emitted+=p.size();return {};};
    check(s.feed(bytes(exact),emit));check(s.finish(emit));KX_CHECK(emitted==protocol::max_payload);
    KX_CHECK(!s.feed(bytes(std::string(protocol::max_payload+1,'x')),emit));
}
KX_TEST(m11_generated_all_transports){
    runtime::DemoSource s;s.generated_lines=2000;runtime::BenchConfig c;c.mode=runtime::Mode::fixed;c.batch=16;c.max_wait_us=0;c.seed=123;c.measurement.timeout_s=20;
    std::uint64_t checksum=0;
    for(auto kind:{transport::Kind::pipe,transport::Kind::socket,transport::Kind::shm}){c.kind=kind;c.measurement.iocp=kind!=transport::Kind::shm;auto r=take(runtime::run_demo(c,s));verify_generated(s,c,r);if(checksum)KX_CHECK(checksum==r.consumer.checksum);checksum=r.consumer.checksum;}
}
KX_TEST(m11_file_order_ring_and_iocp){
    // Large enough to cross 16 KiB reads; mixed CRLF, blank and final non-LF record.
    std::string text;runtime::LogSummary expected;runtime::Digest digest;std::uint64_t seq=0;
    auto append=[&](std::string_view line){text+=line;expected.add(bytes(line));digest.add(++seq,bytes(line));};
    for(int i=0;i<8000;++i){append(i%2?"INFO status=200 latency_us=123\r\n":"WARN status=404 latency_us=8\n");}
    append("\n");append("ERROR status=500 latency_us=99");LogFixture file(text);
    runtime::DemoSource s;s.input=file.path;s.file_depth=8;runtime::BenchConfig c;c.mode=runtime::Mode::queue_adaptive;c.batch=32;c.kind=transport::Kind::shm;c.measurement.timeout_s=20;
    for(auto backend:{io::FileBackend::iocp,io::FileBackend::prefer_ring}){
        s.file_backend=backend;auto r=take(runtime::run_demo(c,s));KX_CHECK(r.logs&&*r.logs==expected&&r.consumer.checksum==digest.checksum);
        KX_CHECK(r.file&&r.file->bytes==text.size()&&r.file->read_operations>1&&r.file->largest_group<=s.file_depth);
        KX_CHECK(r.file->ring_completions==r.file->ring_reads_submitted);
        if(backend==io::FileBackend::iocp){KX_CHECK(!r.file->ring_active&&r.file->iocp.completions==r.file->read_operations);}
        if(r.file->ring_active){KX_CHECK(r.file->ring_submit_calls>0&&r.file->ring_completions==r.file->read_operations);}
        else if(backend==io::FileBackend::prefer_ring)KX_CHECK(r.file->fallback_count>0&&!r.file->fallback_reason.empty());
        std::printf("M11 backend_end=%s; file reads=%llu, groups=%llu, ring submits=%llu, ring reads=%llu, fallback=%llu\n",r.file->ring_active?"ioring":"iocp",static_cast<unsigned long long>(r.file->read_operations),static_cast<unsigned long long>(r.file->groups),static_cast<unsigned long long>(r.file->ring_submit_calls),static_cast<unsigned long long>(r.file->ring_reads_submitted),static_cast<unsigned long long>(r.file->fallback_count));
    }
}
KX_TEST(m11_reject_empty_and_oversized){
    runtime::DemoSource s;runtime::BenchConfig c;c.measurement.timeout_s=10;LogFixture empty("");LogFixture too_long(std::string(protocol::max_payload+1,'x'));
    for(const auto& path:{empty.path,too_long.path}){s.input=path;auto r=runtime::run_demo(c,s);KX_CHECK(!r&&r.error().exit_code()==exit_code::kUsageError);}
}
KX_TEST(m12_drab_aimd_and_guard){
    optimization::Drab d(16,2000,4000,500);KX_CHECK(d.batch()==1&&d.wait_us()==0);
    for(int i=0;i<100;++i)d.observe({100,200,100,50000,30000,true});
    KX_CHECK(d.batch()==16&&d.wait_us()==2000);KX_CHECK(d.remaining_wait(0)==2000&&d.remaining_wait(2000)==0);
    d.observe({100,3900,100,50000,30000,true});KX_CHECK(d.batch()==8&&d.wait_us()==1000);
    d.observe_flush(20000);KX_CHECK(d.remaining_wait(1000)==0);
    d.observe({0,0,0,50000,0,false});KX_CHECK(d.wait_us()==0);
    optimization::Drab guarded(128,100000,1000,2000);guarded.observe({100,100,100,50000,30000,true});KX_CHECK(guarded.wait_us()<=500&&guarded.remaining_wait(0)==0);
    optimization::Drab no_deadline(8,250,0,0);no_deadline.observe({100,100,100,50000,30000,true});KX_CHECK(no_deadline.batch()==2&&no_deadline.wait_us()==250);
}
KX_TEST(m12_feedback_wire_and_flags){
    runtime::IntervalReport report{100,20,8000};auto wire=runtime::encode_interval(report);KX_CHECK(take(runtime::decode_interval(wire))==report);
    KX_CHECK(!runtime::decode_interval(runtime::encode_interval({20,21,8000})));KX_CHECK(!runtime::decode_interval(runtime::encode_interval({20,0,8000})));
    runtime::MeasurementConfig m;m.messages=100;m.log_records=true;m.variable_count=true;m.interval_feedback=true;
    auto offer=take(runtime::encode_measured_offer({transport::Kind::pipe,0,0},m));KX_CHECK(offer[12]==3&&take(runtime::decode_measured_config(offer))==m);
    m.log_records=false;KX_CHECK(!runtime::encode_measured_offer({transport::Kind::pipe,0,0},m));
    std::array<std::uint8_t,protocol::header_size> mark{};
    KX_CHECK(protocol::encode(protocol::Channel::data,{protocol::Type::sample_mark,1,10,0},{},mark));
    KX_CHECK(protocol::decode(protocol::Channel::data,mark));KX_CHECK(!protocol::decode(protocol::Channel::control,mark));
}
KX_TEST(m12_actual_feedback_and_deadline){
    runtime::BenchConfig c;c.kind=transport::Kind::shm;c.mode=runtime::Mode::drab;c.batch=32;c.max_wait_us=1000;c.measurement.messages=3000;c.measurement.consumer_delay_us=100;c.measurement.deadline_us=1;c.measurement.timeout_s=20;
    auto r=take(runtime::run_benchmark(c));KX_CHECK(r.consumer.count==3000&&r.consumer.deadline_misses==3000&&r.decisions>0&&r.deadline_guard_flushes>0);
    KX_CHECK(r.final_batch==1&&r.final_wait_us==0&&r.largest_batch==1&&r.batches==3000&&r.feedback_ns>0);
    KX_CHECK(r.producer_counters.submissions==3000+r.decisions+1&&r.consumer.counters.submissions==3000+r.decisions+1);
}
KX_TEST(m12_drab_demo){
    runtime::DemoSource s;s.generated_lines=3000;runtime::BenchConfig c;c.mode=runtime::Mode::drab;c.batch=16;c.max_wait_us=2000;c.measurement.consumer_delay_us=50;c.measurement.deadline_us=5000;c.measurement.timeout_s=20;
    auto r=take(runtime::run_demo(c,s));verify_generated(s,c,r);KX_CHECK(r.decisions>0&&r.largest_batch<=16&&r.largest_batch_bytes<=runtime::batch_byte_cap);
}
KX_TEST(m12_timer_calibration){auto r=runtime::calibrate_timer_overshoot(process::after(10s));KX_CHECK(r);std::printf("Measured max timer/CV overshoot: %llu us\n",static_cast<unsigned long long>(r.value()));}
