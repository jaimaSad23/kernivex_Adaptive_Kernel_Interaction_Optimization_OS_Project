#include "kernivex/runtime/benchmark.hpp"
#include "kernivex/core/json_writer.hpp"
#include "kernivex/memory/bounded_queue.hpp"
#include "kernivex/telemetry/capabilities.hpp"
#include "kernivex/build_info.hpp"
#include <algorithm>
#include <array>
#include <limits>
#include <thread>
#include <exception>
namespace kernivex::runtime {
namespace {
using core::QpcClock;
using memory::Flow;
using process::Deadline;
core::Error usage(const char* msg) { return core::Error::kernivex("benchmark configuration",msg,exit_code::kUsageError); }
core::Error failure(const char* msg) { return core::Error::kernivex("benchmark",msg,exit_code::kRuntimeError); }
core::Error timeout() { return core::Error::kernivex("benchmark","run deadline exceeded",exit_code::kTimeout); }
core::Error integrity(const char* msg) { return core::Error::kernivex("benchmark",msg,exit_code::kIntegrityFailure); }
core::Error flow_error(Flow f) { return f==Flow::timeout?timeout():failure("queue or pool closed unexpectedly"); }
std::optional<std::uint64_t> ns_between(core::QpcTicks a,core::QpcTicks b) {
    const auto t=core::elapsed_ticks(a,b);
    if(!t||*t<0) return {};
    auto ns=core::ticks_to_nanoseconds(*t);
    if(!ns) return {};
    return static_cast<std::uint64_t>(*ns);
}
// Report a child ERROR if the data plane failed before normal feedback.
// This is best-effort: an abruptly dead process cannot report its error.
core::Error peer_or_original(process::ProducerSession& session,core::Error e,Deadline d) {
    if(e.exit_code()==exit_code::kTimeout||!session.control()||!session.control()->connected()) return e;
    auto f=session.control()->receive((std::min)(d,process::after(std::chrono::milliseconds(200))));
    if(f&&f.value().fields.type==protocol::Type::error&&f.value().fields.epoch==process::initial_epoch)
        return decode_peer_error(f.value().payload);
    return e;
}
// Stop/wake/join before queue and pool destructors on every error path. The
// worker has no ownership of session/transport; only the sender touches them.
struct WorkerGuard {
    std::jthread& worker;
    memory::BoundedQueue& queue;
    memory::BufferPool& pool;
    ~WorkerGuard() { worker.request_stop(); queue.close(); pool.close(); if(worker.joinable()) worker.join(); }
};
void config_json(core::JsonWriter& j,const BenchConfig& c) {
    j.key("config").begin_object().key("mode").string_value(name(c.mode))
        .key("transport_start").string_value(transport::name(c.kind)).key("workload").string_value(workload::name(c.workload))
        .key("messages").uint_value(c.measurement.messages).key("size").uint_value(c.size).key("batch").uint_value(c.batch)
        .key("seed").uint_value(c.seed).key("deadline_us").uint_value(c.measurement.deadline_us)
        .key("exec").string_value(c.measurement.iocp?"iocp":"sync").key("queue_depth").uint_value(1).key("max_wait_us").uint_value(c.max_wait_us)
        .key("consumer_delay_us").uint_value(c.measurement.consumer_delay_us).key("timeout_s").uint_value(c.measurement.timeout_s)
        .key("notify");
    if(c.kind==transport::Kind::shm) j.string_value(transport::name(c.notify)); else j.null_value();
    j.end_object();
}
void latency_json(core::JsonWriter& j,std::string_view key,telemetry::Latencies l) {
    auto us=[](std::uint64_t n){return static_cast<double>(n)/1000.0;};
    j.key(key).begin_object().key("p50").double_value(us(l.p50)).key("p95").double_value(us(l.p95))
        .key("p99").double_value(us(l.p99)).key("max").double_value(us(l.max)).key("samples").uint_value(l.count).end_object();
}
void counters_json(core::JsonWriter& j,const transport::Stats& s) {
    j.begin_object().key("win32_calls").uint_value(s.api_calls()).key("submissions").uint_value(s.submissions)
        .key("completions").uint_value(s.completions).key("notifications").uint_value(s.notifications)
        .key("wakeups").uint_value(s.wakeups).key("late_wakeups").uint_value(s.late_wakeups)
        .key("read_calls").uint_value(s.read_calls).key("write_calls").uint_value(s.write_calls)
        .key("wait_calls").uint_value(s.wait_calls).key("reset_calls").uint_value(s.reset_calls)
        .key("completion_queries").uint_value(s.completion_queries).key("cancel_calls").uint_value(s.cancel_calls)
        .key("peer_checks").uint_value(s.peer_checks).key("socket_error_queries").uint_value(s.socket_error_queries)
        .key("shutdown_calls").uint_value(s.shutdown_calls).end_object();
}
void process_json(core::JsonWriter& j,const telemetry::ProcessStats& p) {
    j.begin_object().key("app_buffer_peak_bytes").uint_value(p.buffer_peak)
        .key("private_bytes_sampled_peak").uint_value(p.private_peak).key("working_set_peak_bytes").uint_value(p.working_set_peak)
        .key("handle_count_sampled_peak").uint_value(p.handles_peak).end_object();
}
void build_json(core::JsonWriter& j) {
    j.key("build").begin_object().key("compiler").string_value(std::string(build_info::kCompilerId)+" "+build_info::kCompilerVersion)
        .key("build_type").string_value(build_info::kBuildType).key("version").string_value(build_info::kVersion)
        .key("milestone").string_value(build_info::kMilestone).key("git_commit").null_value().end_object();
}
}
const char* name(Mode m) noexcept {
    switch(m) { case Mode::static_one:return "static";case Mode::fixed:return "fixed";case Mode::queue_adaptive:return "queue-adaptive"; }
    return "unknown";
}
core::Result<BenchConfig> parse_bench_config(const core::CliParseResult& a) {
    BenchConfig c;
    const auto mode=a.string_value("--mode").value_or("static");
    if(mode=="static") c.mode=Mode::static_one;
    else if(mode=="fixed") c.mode=Mode::fixed;
    else if(mode=="queue-adaptive") c.mode=Mode::queue_adaptive;
    else if(mode=="drab"||mode=="threshold-migration"||mode=="camo"||mode=="independent"||mode=="jaco"||mode=="predictive"||mode=="jaco-x")
        return usage("requested mode is not implemented yet");
    else return usage("unknown benchmark mode");
    const auto t=a.string_value("--transport").value_or("pipe");
    if(t=="pipe") c.kind=transport::Kind::pipe; else if(t=="socket") c.kind=transport::Kind::socket; else if(t=="shm") c.kind=transport::Kind::shm;
    else return usage("unknown transport");
    auto w=workload::parse(a.string_value("--workload").value_or("steady"));
    if(!w) return usage("unknown workload");
    c.workload=*w;
    auto number=[&](const char* key,std::int64_t def){return a.integer_value(key).value_or(def);};
    c.measurement.messages=static_cast<std::uint64_t>(number("--messages",100000));
    c.size=static_cast<std::uint32_t>(number("--size",256));
    c.seed=static_cast<std::uint64_t>(number("--seed",1));
    c.batch=static_cast<std::uint32_t>(number("--batch",c.mode==Mode::static_one?1:c.mode==Mode::fixed?16:128));
    c.max_wait_us=static_cast<std::uint32_t>(number("--max-wait-us",c.mode==Mode::fixed?500:0));
    c.measurement.deadline_us=static_cast<std::uint64_t>(number("--deadline-us",1000));
    c.measurement.consumer_delay_us=static_cast<std::uint64_t>(number("--consumer-delay-us",c.workload==workload::Kind::slow_consumer?50:0));
    c.measurement.timeout_s=static_cast<std::uint64_t>(number("--timeout-s",120));
    if(c.mode==Mode::static_one && c.batch!=1) return usage("static requires --batch 1");
    if(c.mode!=Mode::fixed && c.max_wait_us) return usage("static and queue-adaptive require --max-wait-us 0");
    if(a.has("--notify")&&c.kind!=transport::Kind::shm) return usage("--notify is only valid for shared memory");
    auto notify=a.string_value("--notify").value_or("sleep-flag");
    bool found=false;
    for(auto n:{transport::Notify::per_message,transport::Notify::per_batch,transport::Notify::sleep_flag,transport::Notify::grouped})
        if(notify==transport::name(n)) {c.notify=n;found=true;}
    if(!found) return usage("unknown notification strategy");
    const auto exec=a.string_value("--exec").value_or("sync");
    if(exec!="sync"&&exec!="iocp") return usage("unknown execution mode");
    c.measurement.iocp=exec=="iocp";
    if(c.measurement.iocp&&c.kind==transport::Kind::shm) return usage("IOCP only valid for pipe/socket; shared memory uses events");
    if(number("--queue-depth",1)!=1) return usage("queue depth > 1 requires independent file reads, not an ordered benchmark stream");
    return c;
}
core::Result<BenchResult> run_benchmark(const BenchConfig& c) {
    if(!QpcClock::frequency_valid()) return failure("QPC frequency unavailable");
    // Public entry point also validates configurations constructed without CLI.
    if(c.measurement.messages<1||c.measurement.messages>10000000||c.size<1||c.size>protocol::max_payload||
       c.batch<1||c.batch>transport::max_batch||c.max_wait_us>100000||c.measurement.timeout_s<1||c.measurement.timeout_s>3600||
       c.measurement.deadline_us>10000000||c.measurement.consumer_delay_us>100000||
       c.mode<Mode::static_one||c.mode>Mode::queue_adaptive||c.kind<transport::Kind::pipe||c.kind>transport::Kind::shm||
       c.workload<workload::Kind::steady||c.workload>workload::Kind::slow_consumer||
       c.notify<transport::Notify::per_message||c.notify>transport::Notify::grouped||
       c.seed>static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())||
       (c.measurement.iocp&&c.kind==transport::Kind::shm)||
       (c.mode==Mode::static_one&&c.batch!=1)||(c.mode!=Mode::fixed&&c.max_wait_us)) return usage("invalid configuration");
    const auto d=process::after(std::chrono::seconds(static_cast<std::int64_t>(c.measurement.timeout_s)));
    memory::Budget budget;
    memory::BufferPool pool(budget,benchmark_pool_slots);
    memory::BoundedQueue queue(benchmark_queue_capacity);
    auto exe=process::sibling_executable(L"kernivex_consumer.exe"); if(!exe) return exe.error();
    auto started=process::ProducerSession::start(exe.value(),budget,(std::min)(d,process::after(process::startup_timeout)));
    if(!started) return started.error();
    auto session=std::move(started).value();
    auto connected=begin_data(*session,c.kind,budget,d,transport::default_slots,&c.measurement);
    if(!connected) return connected.error();
    auto data=std::move(connected).value();
    if(c.kind==transport::Kind::shm) { auto r=data->set_notification(c.notify);if(!r) return r.error(); }
    const auto baseline=data->stats();
    telemetry::ProcessMeter meter;
    auto step=meter.sample(budget);if(!step) return step.error();
    const auto origin=QpcClock::now();
    telemetry::Histogram lag;
    std::optional<core::Error> worker_error;
    bool worker_exception=false;
    std::jthread worker([&](std::stop_token stop) {
        try {
            auto generate=[&]() -> core::Result<void> {
                workload::Generator g(c.workload,c.seed,c.size);
                for(std::uint64_t seq=1;seq<=c.measurement.messages;++seq) {
                    const auto arrival=g.next();
                    auto target=qpc_add_ns(origin,arrival.offset_ns);if(!target) return target.error();
                    auto r=wait_until_qpc(target.value(),d,stop);if(!r) return r.error();
                    // Application enqueue attempt starts here, before pool and
                    // queue admission; include those backpressure delays in latency.
                    const auto offered=QpcClock::now();
                    auto late=ns_between(target.value(),offered);
                    if(!late||!lag.add(*late)) return failure("arrival lateness measurement failed");
                    memory::BufferLease lease;
                    auto f=pool.acquire(lease,d);if(f!=Flow::ok) return flow_error(f);
                    if(stop.stop_requested()) return failure("producer cancelled");
                    auto bytes=lease.storage().subspan(protocol::header_size,arrival.bytes);
                    for(std::size_t k=0;k<bytes.size();++k) bytes[k]=static_cast<std::uint8_t>(c.seed+seq*17+k*31);
                    auto n=protocol::encode(protocol::Channel::data,{protocol::Type::data,1,seq,static_cast<std::uint64_t>(offered)},bytes,lease.storage());
                    if(!n) return n.error();
                    if(!lease.set_size(n.value())) return failure("invalid buffer size");
                    f=queue.push(lease,d);if(f!=Flow::ok) return flow_error(f);
                }
                return {};
            };
            auto result=generate(); if(!result) worker_error=result.error();
        } catch(...) { worker_exception=true; }
        queue.close();
    });
    WorkerGuard guard{worker,queue,pool};
    Digest digest;
    BenchResult result;
    std::uint64_t payload_bytes=0;
    std::array<memory::BufferLease,transport::max_batch> leases;
    std::array<protocol::FrameView,transport::max_batch> frames{};
    memory::BufferLease pending;
    while(digest.count<c.measurement.messages) {
        if(std::chrono::steady_clock::now()>=d) return timeout();
        if(!pending) {
            const auto f=queue.pop(pending,d);
            if(f==Flow::closed) break;
            if(f!=Flow::ok) return flow_error(f);
        }
        std::size_t count=0,bytes=0;
        core::QpcTicks flush_at=0;
        // pending is one frame look-ahead, not an extra unbounded queue.
        while(pending) {
            auto decoded=protocol::decode(protocol::Channel::data,pending.bytes());if(!decoded) return decoded.error();
            const auto f=decoded.value();
            if(count&&bytes+pending.bytes().size()>batch_byte_cap) break;
            if(!count&&c.mode==Mode::fixed&&c.max_wait_us) {
                auto limit=qpc_add_ns(static_cast<core::QpcTicks>(f.fields.enqueue_qpc),static_cast<std::int64_t>(c.max_wait_us)*1000);
                if(!limit) return limit.error();
                flush_at=limit.value();
            }
            bytes+=pending.bytes().size();
            leases[count]=std::move(pending); frames[count]=f; ++count;
            if(count==c.batch||bytes==batch_byte_cap||digest.count+count==c.measurement.messages) break;
            // Fixed mode waits only up to the oldest enqueue's limit. Static
            // and queue-adaptive never deliberately wait for an additional frame.
            if(flush_at&&QpcClock::now()>=flush_at) break;
            auto flow=queue.pop(pending);
            if(flow==Flow::would_block&&flush_at) {
                auto left=ns_between(QpcClock::now(),flush_at);
                if(left&&*left) {
                    auto until=(std::min)(d,std::chrono::steady_clock::now()+std::chrono::nanoseconds(static_cast<std::int64_t>(*left)));
                    flow=queue.pop(pending,until);
                }
            }
            if(flow==Flow::closed||flow==Flow::would_block||flow==Flow::timeout) break;
            if(flow!=Flow::ok) return flow_error(flow);
            // If wakeup overshot, preserve this newly popped item for next batch.
            if(flush_at&&QpcClock::now()>=flush_at) break;
        }
        if(!count) return failure("empty batch invariant");
        step=data->send_batch(std::span(frames).first(count),d);
        if(!step) return peer_or_original(*session,step.error(),d);
        for(std::size_t i=0;i<count;++i) {
            digest.add(frames[i].fields.sequence,frames[i].payload);payload_bytes+=frames[i].payload.size();leases[i].reset();
        }
        ++result.batches;
        result.largest_batch=(std::max)(result.largest_batch,std::uint64_t(count));
        result.largest_batch_bytes=(std::max)(result.largest_batch_bytes,std::uint64_t(bytes));
        if(digest.count%1024<count) {step=meter.sample(budget);if(!step) return step.error();}
    }
    // At this point either every requested frame was drained, or the producer
    // closed the queue early. Joining synchronizes worker_error and lag.
    worker.join();
    if(worker_exception) return failure("workload generator threw an exception");
    if(worker_error) return *worker_error;
    if(digest.count!=c.measurement.messages||lag.summary().count!=digest.count) return integrity("incomplete workload generation");
    auto measured=finish_measured(*session,*data,digest,payload_bytes,d);
    if(!measured) return measured.error();
    const auto elapsed=ns_between(origin,QpcClock::now());
    if(!elapsed||!*elapsed) return failure("invalid benchmark duration");
    step=meter.sample(budget);if(!step) return step.error();
    result.elapsed_ns=*elapsed;result.consumer=measured.value();result.producer=meter.stats();
    result.producer_counters=counter_delta(data->stats(),baseline);result.offer_lag=lag.summary();
    data->close();step=session->shutdown(d);if(!step) return step.error();
    return result;
}
std::string bench_json(const BenchConfig& c,const BenchResult& r) {
    core::JsonWriter j;j.begin_object().key("schema").string_value("kernivex.bench.v1").key("status").string_value("ok");
    config_json(j,c);
    const auto& cr=r.consumer;const auto& p=r.producer;const auto& q=cr.process;
    const auto& a=r.producer_counters;const auto& b=cr.counters;
    j.key("integrity").begin_object().key("received").uint_value(cr.count).key("gaps").uint_value(0).key("duplicates").uint_value(0)
        .key("reorders").uint_value(0).key("checksum_ok").bool_value(true).key("checksum").string_value(std::to_string(cr.checksum)).end_object();
    latency_json(j,"latency_us",cr.latency);latency_json(j,"offer_lag_us",r.offer_lag);
    const double seconds=static_cast<double>(r.elapsed_ns)/1e9;
    j.key("elapsed_ns").uint_value(r.elapsed_ns).key("elapsed_s").double_value(seconds).key("throughput_msgs_per_s").double_value(static_cast<double>(cr.count)/seconds)
        .key("payload_bytes").uint_value(cr.payload_bytes).key("throughput_payload_bytes_per_s").double_value(static_cast<double>(cr.payload_bytes)/seconds)
        .key("deadline_misses").uint_value(cr.deadline_misses).key("cpu_ms").begin_object()
        .key("producer").double_value(static_cast<double>(p.cpu_100ns)/10000).key("consumer").double_value(static_cast<double>(q.cpu_100ns)/10000).end_object();
    // Top-level peak fields are maxima of per-process peaks, not sums of
    // nonsimultaneous peaks. Full per-process stats are also included.
    j.key("memory").begin_object().key("app_buffer_peak_bytes").uint_value((std::max)(p.buffer_peak,q.buffer_peak))
        .key("private_bytes_peak").uint_value((std::max)(p.private_peak,q.private_peak))
        .key("working_set_peak_bytes").uint_value((std::max)(p.working_set_peak,q.working_set_peak))
        .key("handle_count_peak").uint_value((std::max)(p.handles_peak,q.handles_peak))
        .key("scope").string_value("max of per-process peaks; private/handle peaks sampled every 1024 messages; buffer budget excludes non-buffer metadata and kernel memory")
        .key("producer");process_json(j,p);j.key("consumer");process_json(j,q);j.end_object();
    j.key("counts").begin_object().key("logical_messages").uint_value(cr.count).key("win32_calls").uint_value(a.api_calls()+b.api_calls())
        .key("submissions").uint_value(a.submissions+b.submissions).key("completions").uint_value(a.completions+b.completions)
        .key("notifications").uint_value(a.notifications+b.notifications).key("wakeups").uint_value(a.wakeups+b.wakeups)
        .key("late_wakeups").uint_value(a.late_wakeups+b.late_wakeups).key("nt_syscalls").string_value("unavailable")
        .key("context_switches").string_value("unavailable").key("scope").string_value("selected data-path wrappers after endpoint setup through EOS; excludes control, pacing, metrics and close; SHM publications are not API calls")
        .key("producer");counters_json(j,a);j.key("consumer");counters_json(j,b);j.end_object();
    j.key("batching").begin_object().key("batches").uint_value(r.batches).key("max_batch_messages").uint_value(r.largest_batch)
        .key("max_batch_bytes").uint_value(r.largest_batch_bytes).key("mean_batch_messages").double_value(static_cast<double>(cr.count)/static_cast<double>(r.batches))
        .key("byte_cap").uint_value(batch_byte_cap).end_object();
    j.key("migration").begin_object().key("count").uint_value(0).key("rollbacks").uint_value(0).key("pause_us_total").uint_value(0).end_object();
    j.key("controller").begin_object().key("decisions").uint_value(0).key("overhead_us_total").uint_value(0).end_object();
    auto system=telemetry::collect_system_info();j.key("capabilities").begin_object().key("windows_build").string_value(system.windows_build)
        .key("ioring").string_value("not probed in this run").key("etw").string_value("unavailable").end_object();
    build_json(j);j.end_object();return j.str();
}
std::string bench_error_json(const BenchConfig& c,const core::Error& e) {
    core::JsonWriter j;j.begin_object().key("schema").string_value("kernivex.bench.v1").key("status").string_value("error")
        .key("exit_code").int_value(e.exit_code()).key("error").string_value(e.to_string());config_json(j,c);
    j.key("integrity").begin_object().key("received").null_value().key("checksum_ok").bool_value(false).end_object();build_json(j);j.end_object();return j.str();
}
}
