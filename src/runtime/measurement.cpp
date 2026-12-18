#include "kernivex/runtime/measurement.hpp"
#include <algorithm>
#include <limits>
#include <thread>
#include <condition_variable>
#include <mutex>
namespace kernivex::runtime {
namespace {
using transport::Stats;
constexpr auto counter_fields=std::array{
    &Stats::submissions,&Stats::completions,&Stats::notifications,&Stats::wakeups,&Stats::late_wakeups,
    &Stats::read_calls,&Stats::write_calls,&Stats::wait_calls,&Stats::reset_calls,&Stats::completion_queries,
    &Stats::cancel_calls,&Stats::peer_checks,&Stats::socket_error_queries,&Stats::shutdown_calls};
using P=telemetry::ProcessStats;
constexpr auto process_fields=std::array{&P::cpu_100ns,&P::private_peak,&P::working_set_peak,&P::handles_peak,&P::buffer_peak};
using L=telemetry::Latencies;
constexpr auto latency_fields=std::array{&L::count,&L::p50,&L::p95,&L::p99,&L::max};
void put(std::span<std::uint8_t> b,std::size_t& offset,std::uint64_t v) noexcept {
    for(unsigned i=0;i<8;++i) b[offset++]=static_cast<std::uint8_t>(v>>(8*i));
}
std::uint64_t get(std::span<const std::uint8_t> b,std::size_t& offset) noexcept {
    std::uint64_t v=0; for(unsigned i=0;i<8;++i) v|=std::uint64_t(b[offset++])<<(8*i); return v;
}
core::Error invalid(const char* msg) { return core::Error::kernivex("measurement",msg,exit_code::kIntegrityFailure); }
bool valid(MeasurementConfig c) {
    return c.messages>=1&&c.messages<=10000000&&c.deadline_us<=10000000&&c.consumer_delay_us<=100000&&c.timeout_s>=1&&c.timeout_s<=3600&&(!c.migration||!c.iocp)&&(!c.variable_count||c.log_records)&&(!c.log_records||c.messages<=5000000);
}
static_assert(MeasuredOffer{}.size()==12+6*8);
static_assert(MeasuredFeedback{}.size()==(1+4+latency_fields.size()+process_fields.size()+counter_fields.size())*8);
}
core::Result<MeasuredOffer> encode_measured_offer(transport::Offer o,MeasurementConfig c) {
    if(!valid(c)||(c.iocp&&o.kind==transport::Kind::shm)) return invalid("invalid measurement settings");
    auto base=transport::encode_offer(o); if(!base) return base.error();
    MeasuredOffer b{}; std::copy(base.value().begin(),base.value().end(),b.begin());
    std::size_t i=12;
    const std::uint64_t flags=(c.iocp?1u:0u)|(c.log_records?2u:0u)|(c.variable_count?4u:0u)|(c.interval_feedback?8u:0u)|(c.migration?16u:0u);
    put(b,i,flags>15?4:flags>1?3:2);put(b,i,c.messages);put(b,i,c.deadline_us);put(b,i,c.consumer_delay_us);put(b,i,c.timeout_s);put(b,i,flags);
    return b;
}
core::Result<MeasurementConfig> decode_measured_config(std::span<const std::uint8_t> b) {
    if(b.size()!=52&&b.size()!=MeasuredOffer{}.size()) return invalid("wrong measured offer size");
    auto o=transport::decode_offer(b.first(12)); if(!o) return o.error();
    std::size_t i=12; const auto version=get(b,i);
    if((b.size()==52&&version!=1)||(b.size()==60&&version!=2&&version!=3&&version!=4)) return invalid("unknown measurement version");
    MeasurementConfig c{get(b,i),get(b,i),get(b,i),get(b,i)};
    if(version>=2) {
        const auto flags=get(b,i);if(flags>(version==2?1u:version==3?15u:31u)) return invalid("invalid measurement flags");
        c.iocp=(flags&1)!=0;c.log_records=(flags&2)!=0;c.variable_count=(flags&4)!=0;c.interval_feedback=(flags&8)!=0;c.migration=(flags&16)!=0;
    }
    if(!valid(c)||(c.iocp&&o.value().kind==transport::Kind::shm)) return invalid("invalid measured offer fields");
    return c;
}
MeasuredFeedback encode_measurement(const MeasurementReport& r) noexcept {
    MeasuredFeedback b{}; std::size_t i=0;
    put(b,i,1);put(b,i,r.count);put(b,i,r.checksum);put(b,i,r.payload_bytes);put(b,i,r.deadline_misses);
    for(auto f:latency_fields) put(b,i,r.latency.*f);
    for(auto f:process_fields) put(b,i,r.process.*f);
    for(auto f:counter_fields) put(b,i,r.counters.*f);
    return b;
}
core::Result<MeasurementReport> decode_measurement(std::span<const std::uint8_t> b) {
    if(b.size()!=MeasuredFeedback{}.size()) return invalid("wrong measured feedback size");
    std::size_t i=0; if(get(b,i)!=1) return invalid("unknown feedback version");
    MeasurementReport r; r.count=get(b,i);r.checksum=get(b,i);r.payload_bytes=get(b,i);r.deadline_misses=get(b,i);
    for(auto f:latency_fields) r.latency.*f=get(b,i);
    for(auto f:process_fields) r.process.*f=get(b,i);
    for(auto f:counter_fields) r.counters.*f=get(b,i);
    const auto& l=r.latency;
    if(r.count==0||r.count>10000000||l.count!=r.count||r.deadline_misses>r.count||
       r.payload_bytes<r.count||r.payload_bytes>r.count*protocol::max_payload||
       l.p50>l.p95||l.p95>l.p99||l.p99>l.max||r.counters.completions>r.counters.submissions||
       r.process.buffer_peak>memory::Budget::default_limit)
        return invalid("invalid feedback counters or latency ordering");
    return r;
}
IntervalFeedback encode_interval(IntervalReport r) noexcept {
    IntervalFeedback out{};std::size_t i=0;put(out,i,1);put(out,i,r.total);put(out,i,r.count);put(out,i,r.p99_ns);return out;
}
core::Result<IntervalReport> decode_interval(std::span<const std::uint8_t> b) {
    if(b.size()!=IntervalFeedback{}.size())return invalid("wrong interval feedback size");
    std::size_t i=0;if(get(b,i)!=1)return invalid("wrong interval feedback version");
    IntervalReport r{get(b,i),get(b,i),get(b,i)};
    if(!r.count||r.count>r.total||r.total>10000000||r.p99_ns>3600000000000ull)return invalid("invalid interval counters");
    return r;
}
core::Result<std::uint64_t> calibrate_timer_overshoot(process::Deadline d) {
    core::UniqueHandle timer(::CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS));
    if(!timer)timer.reset(::CreateWaitableTimerExW(nullptr,nullptr,0,TIMER_ALL_ACCESS));
    if(!timer)return core::Error::last_win32("DRAB timer creation");
    std::mutex m;std::condition_variable cv;std::unique_lock lock(m);std::uint64_t worst=0;
    auto sample=[&](core::QpcTicks start)->core::Result<void>{
        auto ticks=core::elapsed_ticks(start,core::QpcClock::now());
        auto ns=ticks?core::ticks_to_nanoseconds(*ticks):std::nullopt;
        if(!ns||*ns<0)return invalid("invalid timer calibration sample");
        const auto us=(static_cast<std::uint64_t>(*ns)+999)/1000;
        if(us>1000)worst=(std::max)(worst,us-1000);
        return {};
    };
    for(int i=0;i<10;++i){
        if(process::remaining_ms(d)<2)return core::Error::kernivex("DRAB calibration","deadline exceeded",exit_code::kTimeout);
        LARGE_INTEGER due{};due.QuadPart=-10000;auto start=core::QpcClock::now();
        if(!::SetWaitableTimer(timer.get(),&due,0,nullptr,nullptr,FALSE))return core::Error::last_win32("SetWaitableTimer");
        auto wait=::WaitForSingleObject(timer.get(),(std::min)(process::remaining_ms(d),DWORD{1000}));
        if(wait==WAIT_FAILED)return core::Error::last_win32("DRAB timer wait");
        if(wait!=WAIT_OBJECT_0)return core::Error::kernivex("DRAB calibration","timer wait timed out",exit_code::kTimeout);
        auto r=sample(start);if(!r)return r.error();
        if(process::remaining_ms(d)<2)return core::Error::kernivex("DRAB calibration","deadline exceeded",exit_code::kTimeout);
        start=core::QpcClock::now();cv.wait_until(lock,std::chrono::steady_clock::now()+std::chrono::milliseconds(1),[]{return false;});
        r=sample(start);if(!r)return r.error();
    }
    return worst;
}
transport::Stats counter_sum(transport::Stats a,transport::Stats b) noexcept {
    for(auto f:counter_fields) a.*f+=b.*f;
    return a;
}
transport::Stats counter_delta(transport::Stats a,transport::Stats b) noexcept {
    for(auto f:counter_fields) a.*f-=b.*f; // monotonic counters, same endpoint snapshots
    return a;
}
core::Result<core::QpcTicks> qpc_add_ns(core::QpcTicks start,std::int64_t ns) {
    const auto ticks=core::duration_to_ticks(core::TimeUnit::Nanoseconds,ns,core::QpcClock::frequency());
    if(ns<0||start<0||!ticks||*ticks>(std::numeric_limits<std::int64_t>::max)()-start)
        return core::Error::kernivex("QPC","invalid timestamp or duration",exit_code::kRuntimeError);
    return start+*ticks;
}
core::Result<void> wait_until_qpc(core::QpcTicks target,process::Deadline d,std::stop_token stop) {
    for(;;) {
        if(stop.stop_requested()) return core::Error::kernivex("pacing","cancelled",exit_code::kRuntimeError);
        if(std::chrono::steady_clock::now()>=d) return core::Error::kernivex("pacing","run deadline exceeded",exit_code::kTimeout);
        auto ticks=core::elapsed_ticks(core::QpcClock::now(),target);
        if(!ticks) return core::Error::kernivex("pacing","QPC overflow",exit_code::kRuntimeError);
        if(*ticks<=0) return {};
        auto us=core::ticks_to_microseconds(*ticks);
        if(!us) return core::Error::kernivex("pacing","QPC conversion failed",exit_code::kRuntimeError);
        if(*us>=2000 && process::remaining_ms(d)>2) ::Sleep(1);
        else std::this_thread::yield();
    }
}
core::Error decode_peer_error(std::span<const std::uint8_t> b) {
    if(b.size()!=1||(b[0]!=exit_code::kRuntimeError&&b[0]!=exit_code::kIntegrityFailure&&b[0]!=exit_code::kTimeout&&b[0]!=exit_code::kMigrationAmbiguous))
        return invalid("malformed peer ERROR");
    return core::Error::kernivex("consumer","reported failure (details on stderr)",b[0]);
}
}
