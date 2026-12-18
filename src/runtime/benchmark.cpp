#include "kernivex/runtime/benchmark.hpp"
#include "kernivex/optimization/drab.hpp"
#include "kernivex/optimization/calibration.hpp"
#include "kernivex/optimization/jaco.hpp"
#include "kernivex/core/text.hpp"
#include "kernivex/optimization/threshold.hpp"
#include <atomic>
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
constexpr bool joint(Mode m) noexcept {return m==Mode::jaco||m==Mode::predictive||m==Mode::jaco_x;}
constexpr bool drab_batching(Mode m) noexcept {return m==Mode::drab||m==Mode::independent;}
constexpr bool cost_gated(Mode m) noexcept {return m==Mode::camo||m==Mode::independent||joint(m);}
constexpr bool migrating(Mode mode) noexcept {return mode==Mode::threshold_migration||cost_gated(mode);}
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
// CPU accounted to both processes over the migration boundary. Windows
// accounting has finite resolution and includes the producer worker.
core::Result<std::uint64_t> combined_cpu_ticks(HANDLE child) {
    std::uint64_t total=0;
    for(auto h:{::GetCurrentProcess(),child}) {
        FILETIME c{},e{},k{},u{};
        if(!::GetProcessTimes(h,&c,&e,&k,&u))return core::Error::last_win32("CAMO GetProcessTimes");
        const auto ticks=[](FILETIME t){return (std::uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;};
        total+=ticks(k)+ticks(u);
    }
    return total;
}
void camo_json(core::JsonWriter& j,const BenchResult& r, Mode mode,bool robust) {
    const auto& s=r.camo;
    j.key("camo").begin_object().key("model").string_value(joint(mode)?(r.calibrated?(mode==Mode::jaco_x?"jaco-x-m17":"joint-m16"):"safe-default"):(r.calibrated?"calibrated-m15":"provisional-m14"))
        .key("rate_bound").string_value(joint(mode)?(mode==Mode::jaco?"last_observed":robust?"holt_lower":"holt_point"):(r.calibrated?"holt-h10-q90":"0.8*min(last 3 closed rates)"))
        .key("observations").uint_value(s.observations).key("warmup").uint_value(s.warmup)
        .key("insufficient_benefit").uint_value(s.insufficient).key("hysteresis").uint_value(s.streak)
        .key("cooldown").uint_value(s.cooldown).key("invalid").uint_value(s.invalid)
        .key("approvals").uint_value(s.approvals).key("commits").uint_value(s.commits).key("rollbacks").uint_value(s.rollbacks)
        .key("last_rate_lo_msgs_per_s").double_value(s.last_rate_lo)
        .key("last_benefit_us_equivalent").double_value(s.last_benefit_us)
        .key("last_required_us_equivalent").double_value(s.last_required_us)
        .key("last_approved_benefit_us_equivalent").double_value(s.last_approved_benefit_us)
        .key("last_approved_required_us_equivalent").double_value(s.last_approved_required_us)
        .key("last_approved_rate_lo_msgs_per_s").double_value(s.last_approved_rate_lo)
        .key("last_affected_messages").uint_value(s.last_affected)
        .key("last_cpu_us").double_value(s.last_cpu_us)
        .key("last_observed_cost_us_equivalent").double_value(s.last_observed_cost_us)
        .key("last_pair_ewma_us_equivalent").double_value(s.last_estimate_us)
        .key("active_cooldown_us").uint_value(s.active_cooldown_us).end_object();
}
void forecast_json(core::JsonWriter& j,const BenchResult& r) {
    const auto& s=r.forecast_stats;
    j.key("forecast").begin_object().key("horizon_intervals").uint_value(optimization::forecast_horizon)
        .key("observations").uint_value(s.observations).key("errors").uint_value(s.errors)
        .key("mean_absolute_error_msgs_per_s").double_value(s.mean_absolute_error)
        .key("coverage_samples").uint_value(s.coverage_samples).key("coverage_hits").uint_value(s.coverage_hits)
        .key("coverage");
    if(s.coverage_samples)j.double_value(static_cast<double>(s.coverage_hits)/static_cast<double>(s.coverage_samples));else j.null_value();
    j.key("shifts").uint_value(s.shifts).key("invalid").uint_value(s.invalid)
        .key("ready").bool_value(r.forecast&&r.forecast->ready)
        .key("rate_center");
    if(r.forecast)j.double_value(r.forecast->rate);else j.null_value();
    j.key("rate_lower");if(r.forecast&&r.forecast->ready)j.double_value(r.forecast->lower);else j.null_value();
    j.key("rate_upper");if(r.forecast&&r.forecast->ready)j.double_value(r.forecast->upper);else j.null_value();
    j.key("error_q90");if(r.forecast&&r.forecast->ready)j.double_value(r.forecast->error_q90);else j.null_value();
    j.key("mean_size");if(r.forecast)j.double_value(r.forecast->mean_size);else j.null_value();
    j.end_object();
}
// Report a child ERROR if the data plane failed before normal feedback.
// This is best-effort: an abruptly dead process cannot report its error.
core::Error peer_or_original(process::ProducerSession& session,core::Error e,Deadline d) {
    if(e.exit_code()==exit_code::kTimeout||!session.control()||!session.control()->connected()) return e;
    auto f=session.control()->receive((std::min)(d,process::after(std::chrono::milliseconds(200))));
    if(f&&f.value().fields.type==protocol::Type::error&&f.value().fields.epoch==session.epoch())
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
        .key("calibration_provided").bool_value(c.calibration.has_value()).key("notify");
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
    switch(m) { case Mode::static_one:return "static";case Mode::fixed:return "fixed";case Mode::queue_adaptive:return "queue-adaptive";case Mode::drab:return "drab";case Mode::threshold_migration:return "threshold-migration";case Mode::camo:return "camo";case Mode::independent:return "independent";case Mode::jaco:return "jaco";case Mode::predictive:return "predictive";case Mode::jaco_x:return "jaco-x"; }
    return "unknown";
}
core::Result<BenchConfig> parse_bench_config(const core::CliParseResult& a) {
    BenchConfig c;
    const auto mode=a.string_value("--mode").value_or("static");
    if(mode=="static") c.mode=Mode::static_one;
    else if(mode=="fixed") c.mode=Mode::fixed;
    else if(mode=="queue-adaptive") c.mode=Mode::queue_adaptive;
    else if(mode=="drab") c.mode=Mode::drab;
    else if(mode=="threshold-migration") c.mode=Mode::threshold_migration;
    else if(mode=="camo") c.mode=Mode::camo;
    else if(mode=="independent") c.mode=Mode::independent;
    else if(mode=="jaco") c.mode=Mode::jaco;
    else if(mode=="predictive") c.mode=Mode::predictive;
    else if(mode=="jaco-x") c.mode=Mode::jaco_x;
    else return usage("unknown benchmark mode");
    if(auto weight=a.string_value("--weight")) {
        if(c.mode!=Mode::jaco_x)return usage("--weight requires jaco-x");
        constexpr std::array names{"latency","calls","cpu","memory","deadline","migration","uncertainty"};
        bool found=false;
        for(std::size_t i=0;i<names.size();++i) {
            if(*weight==std::string(names[i])+"-half"){c.weight_scales[i]=.5;found=true;}
            if(*weight==std::string(names[i])+"-double"){c.weight_scales[i]=2;found=true;}
        }
        if(!found)return usage("unknown weight term or scale");
        c.weight=*weight;
    }
    if(auto opt=a.string_value("--ablation")) {
        if(c.mode!=Mode::jaco_x)return usage("--ablation requires jaco-x");
        c.ablation=*opt;
        bool known=false;
        for(const char* name:{"none","no-depth","no-notify","no-uncertainty","no-prediction","no-migration","no-hysteresis"})
            if(c.ablation==name)known=true;
        if(!known)return usage("unknown ablation");
    }
    if(auto text=a.string_value("--contention")) {
        if(!parse_contention(*text,c.contention))return usage("unknown contention kind (none|cpu|memory)");
    }
    if(auto path=a.string_value("--calibration")) {
        if(!cost_gated(c.mode)||path->empty())return usage("--calibration requires CAMO or an M16 mode and a nonempty path");
        c.calibration=std::filesystem::path(core::to_wide(*path));
    }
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
    c.batch=static_cast<std::uint32_t>(number("--batch",c.mode==Mode::static_one?1:(c.mode==Mode::fixed||migrating(c.mode))?16:128));
    c.max_wait_us=static_cast<std::uint32_t>(number("--max-wait-us",(c.mode==Mode::fixed||migrating(c.mode))?500:c.mode==Mode::drab?2000:0));
    c.measurement.deadline_us=static_cast<std::uint64_t>(number("--deadline-us",1000));
    c.measurement.consumer_delay_us=static_cast<std::uint64_t>(number("--consumer-delay-us",c.workload==workload::Kind::slow_consumer?50:0));
    c.measurement.timeout_s=static_cast<std::uint64_t>(number("--timeout-s",120));
    if(c.mode==Mode::static_one && c.batch!=1) return usage("static requires --batch 1");
    if(c.mode!=Mode::fixed && c.mode!=Mode::drab && !migrating(c.mode) && c.max_wait_us) return usage("static and queue-adaptive require --max-wait-us 0");
    if(a.has("--notify")&&c.kind!=transport::Kind::shm) return usage("--notify is only valid for shared memory");
    auto notify=a.string_value("--notify").value_or("sleep-flag");
    bool found=false;
    for(auto n:{transport::Notify::per_message,transport::Notify::per_batch,transport::Notify::sleep_flag,transport::Notify::grouped})
        if(notify==transport::name(n)) {c.notify=n;found=true;}
    if(!found) return usage("unknown notification strategy");
    const auto exec=a.string_value("--exec").value_or("sync");
    if(exec!="sync"&&exec!="iocp") return usage("unknown execution mode");
    c.measurement.iocp=exec=="iocp";
    if(migrating(c.mode)&&(c.measurement.iocp||c.notify!=transport::Notify::sleep_flag))return usage("migration mode requires sync and sleep-flag");
    if(c.measurement.iocp&&c.kind==transport::Kind::shm) return usage("IOCP only valid for pipe/socket; shared memory uses events");
    if(number("--queue-depth",1)!=1) return usage("queue depth > 1 requires independent file reads, not an ordered benchmark stream");
    return c;
}
static core::Result<BenchResult> run_pipeline(BenchConfig c,const DemoSource* source) {
    if(c.ablation=="no-depth"&&(!source||!source->input))return usage("no-depth requires file input");
    if(c.contention<ContentionKind::none||c.contention>ContentionKind::memory)return usage("invalid contention kind");
    c.measurement.interval_feedback=drab_batching(c.mode)||joint(c.mode);
    c.measurement.migration=migrating(c.mode);
    c.measurement.log_records=source!=nullptr;
    c.measurement.variable_count=source&&source->input.has_value();
    if(source) {
        if(source->file_depth<1||source->file_depth>16||(!source->input&&(!source->generated_lines||source->generated_lines>max_log_lines)))return usage("invalid demo source");
        c.measurement.messages=source->input?max_log_lines:source->generated_lines;
    }
    if(!QpcClock::frequency_valid()) return failure("QPC frequency unavailable");
    // Public entry point also validates configurations constructed without CLI.
    if(c.measurement.messages<1||c.measurement.messages>10000000||c.size<1||c.size>protocol::max_payload||
       c.batch<1||c.batch>transport::max_batch||c.max_wait_us>100000||c.measurement.timeout_s<1||c.measurement.timeout_s>3600||
       c.measurement.deadline_us>10000000||c.measurement.consumer_delay_us>100000||
       c.mode<Mode::static_one||c.mode>Mode::jaco_x||c.kind<transport::Kind::pipe||c.kind>transport::Kind::shm||
       c.workload<workload::Kind::steady||c.workload>workload::Kind::slow_consumer||
       c.notify<transport::Notify::per_message||c.notify>transport::Notify::grouped||
       c.seed>static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())||
       (c.measurement.iocp&&c.kind==transport::Kind::shm)||
       (c.mode==Mode::static_one&&c.batch!=1)||(c.mode!=Mode::fixed&&c.mode!=Mode::drab&&!migrating(c.mode)&&c.max_wait_us)||
       (c.measurement.migration&&(c.measurement.iocp||c.notify!=transport::Notify::sleep_flag))||
       (c.mode!=Mode::threshold_migration&&(c.test_migration_every||c.test_migration_target||c.test_migration_fault!=MigrationFault::none))||
       (!c.test_migration_every&&(c.test_migration_target||c.test_migration_fault!=MigrationFault::none))) return usage("invalid configuration");
    std::optional<optimization::CalibrationTable> table;
    if(!c.calibration && (joint(c.mode)||c.mode==Mode::independent)) {
        const std::filesystem::path standard="benchmarks/calibration/default.json";
        if(std::filesystem::exists(standard))c.calibration=standard;
    }
    if(c.calibration) {
        if(!cost_gated(c.mode))return usage("--calibration requires CAMO or an M16 mode");
        auto loaded=optimization::load_calibration(*c.calibration);if(!loaded)return loaded.error();
        const auto sys=telemetry::collect_system_info();
        const auto compiler=std::string(build_info::kCompilerId)+" "+build_info::kCompilerVersion;
        if(loaded.value().windows_build!=sys.windows_build||loaded.value().compiler!=compiler||
           loaded.value().build_type!=build_info::kBuildType||loaded.value().logical_processors!=sys.logical_processors)
            return usage("calibration Windows build, compiler, configuration or processor count differs; recalibrate");
        table=std::move(loaded).value();
    }
    const auto d=process::after(std::chrono::seconds(static_cast<std::int64_t>(c.measurement.timeout_s)));
    BenchResult result; result.migration.final_kind=c.kind;
    optimization::Threshold threshold(c.kind);
    optimization::Camo camo;
    optimization::ConservativeRate conservative_rate;
    optimization::Forecaster forecaster;
    optimization::JointPolicy joint_policy;
    optimization::Setting active{c.kind,joint(c.mode)?1u:c.batch,joint(c.mode)?0u:c.max_wait_us};
    std::optional<optimization::Setting> approved_setting;
    double model_rate=0,model_size=0;
    const bool extended=c.mode==Mode::jaco_x;
    optimization::JointOptions options;
    options.weight_scales=c.weight_scales;
    options.extended=extended;options.use_uncertainty=c.ablation!="no-uncertainty";
    options.fixed_notify=c.ablation=="no-notify";
    options.allow_migration=c.ablation!="no-migration";
    options.hysteresis=c.ablation!="no-hysteresis";
    if(extended&&source&&source->input&&c.ablation!="no-depth")options.max_depth=std::min(8u,source->file_depth);
    if(options.fixed_notify&&c.kind==transport::Kind::shm)active.notify=transport::Notify::per_batch;
    auto notify=extended?active.notify:c.notify;
    std::atomic<unsigned> requested_depth{1};
    std::array<std::atomic<double>,4> read_group_us{};
    std::uint64_t drab_offered=0;
    result.calibrated=table.has_value();
    if(drab_batching(c.mode)) {
        auto calibration=calibrate_timer_overshoot(d);if(!calibration)return calibration.error();
        result.timer_overshoot_us=calibration.value();
    }
    optimization::Drab drab(c.batch,c.max_wait_us,c.measurement.deadline_us,result.timer_overshoot_us);
    memory::Budget budget;
    memory::BufferPool pool(budget,benchmark_pool_slots);
    memory::BoundedQueue queue(benchmark_queue_capacity);
    // Controlled contention (section 16): separate helper process, stopped when this run ends.
    auto load=ContentionLoad::start(c.contention,static_cast<std::uint32_t>(c.measurement.timeout_s+10));
    if(!load)return load.error();
    if(load.value())result.contention=load.value()->info();
    auto exe=process::sibling_executable(L"kernivex_consumer.exe"); if(!exe) return exe.error();
    auto started=process::ProducerSession::start(exe.value(),budget,(std::min)(d,process::after(process::startup_timeout)));
    if(!started) return started.error();
    auto session=std::move(started).value();
    auto connected=begin_data(*session,c.kind,budget,d,transport::default_slots,&c.measurement);
    if(!connected) return connected.error();
    auto data=std::move(connected).value();
    if(c.kind==transport::Kind::shm) { auto r=data->set_notification(notify);if(!r) return r.error(); }
    EpochCounters counters; counters.baseline=data->stats();
    telemetry::ProcessMeter meter;
    auto step=meter.sample(budget);if(!step) return step.error();
    const auto origin=QpcClock::now();
    telemetry::Histogram lag;
    std::optional<core::Error> worker_error;
    bool worker_exception=false;
    std::atomic<std::uint64_t> offered_count{0};
    std::optional<io::FileReadStats> file_stats;
    std::uint64_t queue_backpressure_events=0; // worker-owned until join
    auto push=[&](memory::BufferLease& lease) {
        if(!c.measurement.migration)return queue.push(lease,d);
        auto flow=queue.push(lease);
        if(flow==Flow::would_block){++queue_backpressure_events;flow=queue.push(lease,d);}
        return flow;
    };
    std::jthread worker([&](std::stop_token stop) {
        try {
            auto generate=[&]() -> core::Result<void> {
                if(source) {
                    std::uint64_t seq=0;
                    auto emit=[&](std::span<const std::uint8_t> bytes)->core::Result<void> {
                        if(stop.stop_requested())return failure("log producer cancelled");
                        if(std::chrono::steady_clock::now()>=d)return timeout();
                        if(bytes.empty()||bytes.size()>protocol::max_payload||seq>=c.measurement.messages)return usage("log line size/count limit exceeded");
                        const auto offered=QpcClock::now();++seq;if(drab_batching(c.mode)||c.measurement.migration)++offered_count;
                        if(!lag.add(0))return failure("log count overflow");
                        memory::BufferLease lease;auto flow=pool.acquire(lease,d);if(flow!=Flow::ok)return flow_error(flow);
                        auto n=protocol::encode(protocol::Channel::data,{protocol::Type::data,1,seq,static_cast<std::uint64_t>(offered)},bytes,lease.storage());
                        if(!n)return n.error();
                        if(!lease.set_size(n.value()))return failure("invalid log buffer size");
                        flow=push(lease);if(flow!=Flow::ok)return flow_error(flow);return {};
                    };
                    if(source->input) {
                        auto reservation=budget.reserve(protocol::max_payload);if(!reservation)return failure("log splitter buffer budget exhausted");
                        LogSplitter splitter;
                        auto reader=io::FileReader::open(*source->input,budget,source->file_backend,source->file_depth);if(!reader)return reader.error();
                        while(!stop.stop_requested()) {
                            const unsigned depth=requested_depth.load(std::memory_order_relaxed);
                            const auto begin=std::chrono::steady_clock::now();
                            auto chunk=extended?reader.value()->read_next(depth,d):reader.value()->read_next_adaptive(d);
                            if(!chunk)return chunk.error();
                            if(extended&&chunk.value().size()==depth*16384u) {
                                auto& slot=read_group_us[depth==8?3:depth==4?2:depth==2?1:0];
                                double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-begin).count();
                                const double prior=slot.load(std::memory_order_relaxed);
                                slot.store(prior>0?.8*prior+.2*us:us,std::memory_order_relaxed);
                            }
                            if(chunk.value().empty())break;
                            auto r=splitter.feed(chunk.value(),emit);if(!r)return r.error();
                        }
                        if(stop.stop_requested())return failure("log producer cancelled");
                        auto r=splitter.finish(emit);if(!r)return r.error();
                        file_stats=reader.value()->stats();
                    } else {
                        // Generated records are at most 128 bytes; one transient record, not a stored dataset.
                        auto reservation=budget.reserve(128);if(!reservation)return failure("log generator buffer budget exhausted");
                        for(std::uint64_t n=1;n<=source->generated_lines;++n) {
                            auto line=generated_log(c.seed,n);
                            auto r=emit(std::span(reinterpret_cast<const std::uint8_t*>(line.data()),line.size()));if(!r)return r.error();
                        }
                    }
                    if(!seq)return usage("empty log file; at least one record required");
                    return {};
                }
                workload::Generator g(c.workload,c.seed,c.size);
                for(std::uint64_t seq=1;seq<=c.measurement.messages;++seq) {
                    const auto arrival=g.next();
                    auto target=qpc_add_ns(origin,arrival.offset_ns);if(!target) return target.error();
                    auto r=wait_until_qpc(target.value(),d,stop);if(!r) return r.error();
                    // Application enqueue attempt starts here, before pool and
                    // queue admission; include those backpressure delays in latency.
                    const auto offered=QpcClock::now();
                    if(drab_batching(c.mode)||c.measurement.migration)++offered_count;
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
                    f=push(lease);if(f!=Flow::ok) return flow_error(f);
                }
                return {};
            };
            auto result=generate(); if(!result) worker_error=result.error();
        } catch(...) { worker_exception=true; }
        queue.close();
    });
    WorkerGuard guard{worker,queue,pool};
    Digest digest;
    LogSummary expected_logs;
    auto interval_start=std::chrono::steady_clock::now();
    std::uint64_t last_sample=0,last_offered=0,busy_us=0;
    std::uint64_t next_test=c.test_migration_every;
    std::uint64_t last_camo_sent=0,last_camo_bytes=0,last_camo_batches=0;
    auto next_decision=interval_start+std::chrono::milliseconds(50);
    auto last_decision=interval_start;
    std::size_t last_queue=0;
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
        // An interval with no sent records carries no P99 evidence. Clear
        // intentional wait after an idle interval instead of inventing a sample.
        if(drab_batching(c.mode)&&digest.count==last_sample&&std::chrono::steady_clock::now()-interval_start>=std::chrono::milliseconds(50))drab.observe({});
        const auto target_batch=drab_batching(c.mode)?drab.batch():active.batch;
        // pending is one frame look-ahead, not an extra unbounded queue.
        while(pending) {
            auto decoded=protocol::decode(protocol::Channel::data,pending.bytes());if(!decoded) return decoded.error();
            const auto f=decoded.value();
            if(count&&bytes+pending.bytes().size()>batch_byte_cap) break;
            if(!count&&(c.mode==Mode::fixed||migrating(c.mode))&&!drab_batching(c.mode)&&active.wait_us) {
                auto limit=qpc_add_ns(static_cast<core::QpcTicks>(f.fields.enqueue_qpc),static_cast<std::int64_t>(active.wait_us)*1000);
                if(!limit) return limit.error();
                flush_at=limit.value();
            }
            if(!count&&drab_batching(c.mode)) {
                auto now=QpcClock::now();auto age=ns_between(static_cast<core::QpcTicks>(f.fields.enqueue_qpc),now);
                if(!age)return failure("invalid DRAB oldest age");
                const auto remaining=drab.remaining_wait((*age+999)/1000);
                auto limit=qpc_add_ns(now,static_cast<std::int64_t>(remaining)*1000);if(!limit)return limit.error();
                flush_at=limit.value();
            }
            bytes+=pending.bytes().size();
            leases[count]=std::move(pending); frames[count]=f; frames[count].fields.epoch=session->epoch(); ++count;
            if(count==target_batch||bytes==batch_byte_cap||digest.count+count==c.measurement.messages) break;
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
        const auto flush_start=QpcClock::now();
        if(drab_batching(c.mode)&&c.measurement.deadline_us) {
            auto age=ns_between(static_cast<core::QpcTicks>(frames[0].fields.enqueue_qpc),flush_start);
            if(!age)return failure("invalid DRAB dispatch age");
            if((*age+999)/1000+drab.flush_us()+result.timer_overshoot_us+50>=c.measurement.deadline_us)++result.deadline_guard_flushes;
        }
        step=data->send_batch(std::span(frames).first(count),d);
        if(!step) return peer_or_original(*session,step.error(),d);
        const auto ns=ns_between(flush_start,QpcClock::now());if(!ns)return failure("invalid batch send duration");
        result.send_wall_ns+=*ns;
        if(drab_batching(c.mode)) {
            const auto us=(*ns+999)/1000;drab.observe_flush(us);busy_us+=us;
        }
        for(std::size_t i=0;i<count;++i) {
            if(source)expected_logs.add(frames[i].payload);
            digest.add(frames[i].fields.sequence,frames[i].payload);payload_bytes+=frames[i].payload.size();leases[i].reset();
        }
        ++result.batches;
        result.largest_batch=(std::max)(result.largest_batch,std::uint64_t(count));
        result.largest_batch_bytes=(std::max)(result.largest_batch_bytes,std::uint64_t(bytes));
        const bool joint_due=joint(c.mode)&&std::chrono::steady_clock::now()>=next_decision;
        if(c.measurement.interval_feedback && (joint_due||
           (drab_batching(c.mode)&&std::chrono::steady_clock::now()-interval_start>=std::chrono::milliseconds(50)))) {
            // This marker is an interval sampling barrier, NOT a migration drain.
            // It is sent between batches; the consumer has received all preceding DATA.
            const auto barrier_start=QpcClock::now();
            const protocol::FrameView mark{{protocol::Type::sample_mark,session->epoch(),digest.count,0},{}};
            step=data->send_batch(std::span(&mark,1),d);if(!step)return peer_or_original(*session,step.error(),d);
            auto frame=session->control()->receive(d);if(!frame)return frame.error();
            if(frame.value().fields.type==protocol::Type::error)return decode_peer_error(frame.value().payload);
            if(frame.value().fields.type!=protocol::Type::feedback||frame.value().fields.epoch!=session->epoch())return integrity("expected interval feedback");
            auto observed=decode_interval(frame.value().payload);if(!observed)return observed.error();
            if(observed.value().total!=digest.count||observed.value().count!=digest.count-last_sample)return integrity("interval feedback boundary mismatch");
            auto overhead=ns_between(barrier_start,QpcClock::now());if(!overhead)return failure("invalid feedback duration");result.feedback_ns+=*overhead;
            const auto decision_start=QpcClock::now();const auto now=std::chrono::steady_clock::now();
            const auto elapsed=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(now-interval_start).count());
            const auto offered=offered_count.load();const auto q=queue.size();
            if(joint(c.mode))joint_policy.observe_latency(static_cast<double>(observed.value().p99_ns)/1000);
            else drab.observe({observed.value().count,(observed.value().p99_ns+999)/1000,offered-drab_offered,elapsed,busy_us,q>last_queue});
            auto decision=ns_between(decision_start,QpcClock::now());if(!decision)return failure("invalid decision time");result.controller_ns+=*decision;if(c.mode==Mode::drab)++result.decisions;
            interval_start=now;last_sample=digest.count;drab_offered=offered;last_queue=q;busy_us=0;
        }
        if(c.measurement.migration&&digest.count<c.measurement.messages) {
            bool issued_forecast=false;
            std::optional<transport::Kind> target;
            const auto now=std::chrono::steady_clock::now();
            if(c.test_migration_every) {
                if(digest.count>=next_test) {
                    next_test=digest.count+c.test_migration_every;
                    const auto current=data->offer().kind;
                    target=c.test_migration_target.value_or(current==transport::Kind::pipe?transport::Kind::socket:
                        current==transport::Kind::socket?transport::Kind::shm:transport::Kind::pipe);
                    if(*target==current)target.reset();
                }
            } else if(joint(c.mode)?joint_due:now>=next_decision) {
                const auto observed=offered_count.load();
                const auto us=std::chrono::duration_cast<std::chrono::microseconds>(now-last_decision).count();
                const auto decision_start=QpcClock::now();
                if(cost_gated(c.mode)) {
                    auto rate=conservative_rate.observe(observed-last_offered,static_cast<std::uint64_t>(us));
                    const auto sent=digest.count-last_camo_sent,groups=result.batches-last_camo_batches;
                    auto elapsed=ns_between(origin,QpcClock::now());if(!elapsed)return failure("invalid CAMO time");
                    const double size=sent?static_cast<double>(payload_bytes-last_camo_bytes)/static_cast<double>(sent):0;
                    const double batch=groups?static_cast<double>(sent)/static_cast<double>(groups):1;
                    if(us>0&&sent)result.forecast=forecaster.observe(static_cast<double>(observed-last_offered)*1e6/static_cast<double>(us),size);
                    const double observed_rate=us>0?static_cast<double>(observed-last_offered)*1e6/static_cast<double>(us):0;
                    if(c.mode==Mode::independent&&data->offer().kind==transport::Kind::shm) {
                        auto desired=observed_rate>=20000?transport::Notify::grouped:transport::Notify::sleep_flag;
                        if(desired!=notify){step=data->set_notification(desired);if(!step)return step.error();notify=desired;}
                    }
                    if(joint(c.mode)) {
                        approved_setting.reset();
                        const bool ready=table&&result.forecast&&(c.mode==Mode::jaco||result.forecast->ready);
                        if(ready) {
                            // A1 no-prediction: JACO-X decides from the last observed rate and size.
                            const bool reactive=c.mode==Mode::jaco||c.ablation=="no-prediction";
                            model_rate=reactive?observed_rate:result.forecast->rate;
                            model_size=reactive?size:result.forecast->mean_size;
                            issued_forecast=true;
                            options.lower_rate=result.forecast->lower;options.upper_rate=result.forecast->upper;
                            if(c.ablation=="no-prediction") { // keep the interval around the observed point rate valid
                                options.lower_rate=(std::min)(options.lower_rate,model_rate);
                                options.upper_rate=(std::max)(options.upper_rate,model_rate);
                            }
                            if(extended)for(std::size_t i=0;i<read_group_us.size();++i)options.read_group_us[i]=read_group_us[i].load(std::memory_order_relaxed);
                            auto decision=joint_policy.choose(*table,camo,active,c.batch,c.max_wait_us,c.measurement.deadline_us,
                                model_rate,model_size,*elapsed/1000,options);
                            result.candidate_evaluations+=decision.evaluations;
                            result.fallback_windows+=decision.fallback;
                            if(active!=decision.local){active=decision.local;++result.policy_changes;}
                            approved_setting=decision.migration;
                            if(approved_setting)target=approved_setting->kind;
                        } else {
                            active={data->offer().kind,1,0,options.fixed_notify&&data->offer().kind==transport::Kind::shm?transport::Notify::per_batch:transport::Notify::sleep_flag,1};++result.fallback_windows;
                            joint_policy.reset();camo.warmup();
                        }
                    } else if(table) {
                        if(result.forecast&&result.forecast->ready&&sent&&groups) {
                            const auto& f=*result.forecast;
                            optimization::TransportCosts costs{};
                            std::array<bool,3> eligible{};
                            bool complete=true;
                            for(auto kind:{transport::Kind::pipe,transport::Kind::socket,transport::Kind::shm}) {
                                const auto p=table->predict(kind,false,c.mode==Mode::independent?notify:c.notify,f.mean_size,batch,c.mode==Mode::independent?drab.wait_us():c.max_wait_us,f.lower,f.upper);
                                if(!p){complete=false;break;}
                                const auto i=static_cast<std::size_t>(kind)-1;
                                costs[i]=p->message_cost();eligible[i]=p->feasible;
                            }
                            if(complete)target=camo.observe(*elapsed/1000,data->offer().kind,f.lower,costs,
                                session->state()==process::State::running,eligible).target;
                            else camo.warmup();
                        } else camo.warmup();
                    } else if(rate&&sent&&groups) {
                        const auto costs=optimization::provisional_costs(*rate,size,batch);
                        target=camo.observe(*elapsed/1000,data->offer().kind,*rate,costs,session->state()==process::State::running).target;
                    } else camo.warmup();
                    last_camo_sent=digest.count;last_camo_bytes=payload_bytes;last_camo_batches=result.batches;
                } else target=threshold.observe(data->offer().kind,observed-last_offered,static_cast<std::uint64_t>(us));
                ++result.decisions;
                auto decision=ns_between(decision_start,QpcClock::now());if(!decision)return failure("invalid decision time");
                result.controller_ns+=*decision;
                last_offered=observed;last_decision=now;next_decision=now+std::chrono::milliseconds(50);
            }
            if(target) {
                std::uint64_t before_cpu=0,before_offered=0,before_queue=0;
                if(cost_gated(c.mode)) {
                    auto cpu=combined_cpu_ticks(session->child_handle());if(!cpu)return cpu.error();before_cpu=cpu.value();
                    before_offered=offered_count.load();before_queue=queue.size()+(pending?1u:0u);
                }
                const auto start=QpcClock::now();
                const auto fault=result.migration.count+result.migration.rollbacks==0?c.test_migration_fault:MigrationFault::none;
                const auto next_notify=approved_setting?approved_setting->notify:c.notify;
                auto migrated=migrate_producer(*session,data,budget,counters,*target,digest.count,next_notify,d,fault);
                if(!migrated)return migrated.error();
                if(migrated.value())++result.migration.count;else ++result.migration.rollbacks;
                result.migration.final_kind=data->offer().kind;
                if(migrated.value()){
                    notify=next_notify;
                    if(approved_setting){active=*approved_setting;++result.policy_changes;}
                    active.kind=data->offer().kind;
                }
                auto pause=ns_between(start,QpcClock::now());if(!pause)return failure("invalid migration duration");
                result.migration.pause_ns+=*pause;
                if(cost_gated(c.mode)) {
                    const auto after_offered=offered_count.load();
                    auto cpu=combined_cpu_ticks(session->child_handle());if(!cpu)return cpu.error();
                    if(cpu.value()<before_cpu)return failure("CAMO CPU clock moved backwards");
                    auto elapsed=ns_between(origin,QpcClock::now());if(!elapsed)return failure("invalid CAMO outcome time");
                    const auto affected=(std::max)(std::uint64_t{1},before_queue+after_offered-before_offered);
                    if(!camo.record_outcome(*elapsed/1000,migrated.value(),static_cast<double>(*pause)/1000,
                        affected,static_cast<double>(cpu.value()-before_cpu)/10))return failure("invalid CAMO outcome");
                    conservative_rate.reset();
                    last_camo_sent=digest.count;last_camo_bytes=payload_bytes;last_camo_batches=result.batches;
                }
                // Do not turn a migration pause into a low-load policy sample.
                threshold.reset();last_offered=offered_count.load();
                last_decision=std::chrono::steady_clock::now();next_decision=last_decision+std::chrono::milliseconds(50);
                step=meter.sample(budget);if(!step)return step.error();
            }
            if(extended){
                requested_depth.store(active.depth,std::memory_order_relaxed);
                if(active.kind==transport::Kind::shm&&notify!=active.notify) {
                    step=data->set_notification(active.notify);if(!step)return step.error();
                    notify=active.notify;
                }
            }
            if(issued_forecast)joint_policy.expect_interval(*table,active,model_rate,model_size);
        }
        if(digest.count%1024<count) {step=meter.sample(budget);if(!step) return step.error();}
    }
    // At this point either every requested frame was drained, or the producer
    // closed the queue early. Joining synchronizes worker_error and lag.
    worker.join();
    result.queue_backpressure_events=queue_backpressure_events;
    result.final_depth=active.depth;result.final_notify=notify;
    result.correction_samples=joint_policy.correction_samples();
    result.camo=camo.stats();
    result.forecast_stats=forecaster.stats();
    if(worker_exception) return failure("workload generator threw an exception");
    if(worker_error) return *worker_error;
    if(!digest.count||(!c.measurement.variable_count&&digest.count!=c.measurement.messages)||lag.summary().count!=digest.count) return integrity("incomplete workload generation");
    auto measured=finish_measured(*session,*data,digest,payload_bytes,d);
    if(!measured) return measured.error();
    if(source) {
        auto frame=session->control()->receive(d);if(!frame)return frame.error();
        if(frame.value().fields.type==protocol::Type::error)return decode_peer_error(frame.value().payload);
        if(frame.value().fields.type!=protocol::Type::feedback||frame.value().fields.epoch!=session->epoch())return integrity("expected log summary feedback");
        auto logs=decode_log_summary(frame.value().payload);if(!logs)return logs.error();
        if(logs.value()!=expected_logs)return integrity("producer/consumer log summary mismatch");
        if(file_stats&&file_stats->bytes!=payload_bytes)return integrity("file bytes and delivered log bytes differ");
        result.logs=logs.value();result.file=file_stats;
    }
    result.final_batch=drab_batching(c.mode)?drab.batch():active.batch;
    result.final_wait_us=drab_batching(c.mode)?drab.wait_us():active.wait_us;
    const auto elapsed=ns_between(origin,QpcClock::now());
    if(!elapsed||!*elapsed) return failure("invalid benchmark duration");
    step=meter.sample(budget);if(!step) return step.error();
    result.elapsed_ns=*elapsed;result.consumer=measured.value();result.producer=meter.stats();
    result.producer_counters=counters.total(*data);result.offer_lag=lag.summary();
    data->close();step=session->shutdown(d);if(!step) return step.error();
    return result;
}
core::Result<BenchResult> run_benchmark(const BenchConfig& c) {return run_pipeline(c,nullptr);}
core::Result<BenchResult> run_demo(const BenchConfig& c,const DemoSource& source) {return run_pipeline(c,&source);}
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
        .key("byte_cap").uint_value(batch_byte_cap).key("send_wall_ns").uint_value(r.send_wall_ns).end_object();
    j.key("migration").begin_object().key("count").uint_value(r.migration.count).key("rollbacks").uint_value(r.migration.rollbacks)
        .key("pause_us_total").double_value(static_cast<double>(r.migration.pause_ns)/1000).key("transport_end").string_value(transport::name(r.migration.final_kind)).key("queue_backpressure_events").uint_value(r.queue_backpressure_events).end_object();
        j.key("contention").begin_object().key("kind").string_value(name(r.contention.kind)).key("helper_threads").uint_value(r.contention.threads)
        .key("mib_per_thread").uint_value(r.contention.mib_per_thread).key("separate_process").bool_value(r.contention.kind!=ContentionKind::none).end_object();
    j.key("controller").begin_object().key("decisions").uint_value(r.decisions).key("overhead_us_total").double_value(static_cast<double>(r.controller_ns)/1000)
        .key("feedback_us_total").double_value(static_cast<double>(r.feedback_ns)/1000).key("timer_overshoot_us").uint_value(r.timer_overshoot_us)
        .key("deadline_guard_flushes").uint_value(r.deadline_guard_flushes).key("final_batch").uint_value(r.final_batch).key("final_wait_us").uint_value(r.final_wait_us).end_object();
    if(cost_gated(c.mode)){camo_json(j,r,c.mode,c.mode==Mode::jaco_x&&c.ablation!="no-uncertainty");forecast_json(j,r);}
    if(joint(c.mode))j.key("joint_policy").begin_object()
        .key("rate_input").string_value((c.mode==Mode::jaco||c.ablation=="no-prediction")?"last_observed":"holt_point")
        .key("weight").string_value(c.weight).key("ablation").string_value(c.ablation).key("final_read_depth").uint_value(r.final_depth)
        .key("final_notify").string_value(r.migration.final_kind==transport::Kind::shm?transport::name(r.final_notify):"kernel")
        .key("uncertainty_enabled").bool_value(c.mode==Mode::jaco_x&&c.ablation!="no-uncertainty")
        .key("candidate_evaluations").uint_value(r.candidate_evaluations)
        .key("correction_samples").uint_value(r.correction_samples).key("changes").uint_value(r.policy_changes).key("fallback_windows").uint_value(r.fallback_windows).end_object();
    auto system=telemetry::collect_system_info();j.key("capabilities").begin_object().key("windows_build").string_value(system.windows_build)
        .key("logical_processors").uint_value(system.logical_processors).key("ioring").string_value("not probed in this run").key("etw").string_value("unavailable").end_object();
    build_json(j);j.end_object();return j.str();
}
std::string demo_json(const BenchConfig& c,const DemoSource& source,const BenchResult& r) {
    core::JsonWriter j;const auto& logs=*r.logs;
    j.begin_object().key("schema").string_value("kernivex.demo.v1").key("status").string_value("ok")
        .key("source").string_value(source.input?"file":"generated").key("mode").string_value(name(c.mode)).key("transport").string_value(transport::name(c.kind))
        .key("exec").string_value(c.measurement.iocp?"iocp":"sync").key("lines").uint_value(logs.lines).key("bytes").uint_value(logs.bytes)
        .key("checksum").string_value(std::to_string(r.consumer.checksum)).key("checksum_ok").bool_value(true).key("summary_match").bool_value(true)
        .key("severity").begin_object();
    constexpr std::array names{"DEBUG","INFO","WARN","ERROR","unknown"};for(std::size_t i=0;i<names.size();++i)j.key(names[i]).uint_value(logs.severity[i]);j.end_object();
    std::array<std::pair<std::uint64_t,unsigned>,500> top{};for(unsigned i=0;i<top.size();++i)top[i]={logs.status[i],100+i};
    std::sort(top.begin(),top.end(),[](auto a,auto b){return a.first!=b.first?a.first>b.first:a.second<b.second;});
    j.key("top_status_codes").begin_array();for(unsigned i=0;i<5&&top[i].first;++i)j.begin_object().key("code").uint_value(top[i].second).key("count").uint_value(top[i].first).end_object();
    j.end_array().key("unknown_status").uint_value(logs.status[500]).key("logged_latency_us").begin_object().key("samples").uint_value(logs.latency_count).key("mean");
    if(logs.latency_count)j.double_value(static_cast<double>(logs.latency_sum_us)/static_cast<double>(logs.latency_count));else j.null_value();
    j.key("max").uint_value(logs.latency_max_us).end_object();latency_json(j,"ipc_latency_us",r.consumer.latency);
    j.key("elapsed_ns").uint_value(r.elapsed_ns).key("throughput_lines_per_s").double_value(static_cast<double>(logs.lines)*1e9/static_cast<double>(r.elapsed_ns))
        .key("deadline_misses").uint_value(r.consumer.deadline_misses).key("batches").uint_value(r.batches)
        .key("controller").begin_object().key("decisions").uint_value(r.decisions).key("timer_overshoot_us").uint_value(r.timer_overshoot_us)
        .key("feedback_us_total").double_value(static_cast<double>(r.feedback_ns)/1000).key("overhead_us_total").double_value(static_cast<double>(r.controller_ns)/1000)
        .key("deadline_guard_flushes").uint_value(r.deadline_guard_flushes).key("final_batch").uint_value(r.final_batch).key("final_wait_us").uint_value(r.final_wait_us).end_object();
    j.key("contention").begin_object().key("kind").string_value(name(r.contention.kind)).key("helper_threads").uint_value(r.contention.threads)
        .key("mib_per_thread").uint_value(r.contention.mib_per_thread).key("separate_process").bool_value(r.contention.kind!=ContentionKind::none).end_object();
    j.key("migration").begin_object().key("count").uint_value(r.migration.count).key("rollbacks").uint_value(r.migration.rollbacks)
        .key("pause_us_total").double_value(static_cast<double>(r.migration.pause_ns)/1000).key("transport_end").string_value(transport::name(r.migration.final_kind)).key("queue_backpressure_events").uint_value(r.queue_backpressure_events).end_object();
    if(cost_gated(c.mode)){camo_json(j,r,c.mode,c.mode==Mode::jaco_x&&c.ablation!="no-uncertainty");forecast_json(j,r);}
    if(joint(c.mode))j.key("joint_policy").begin_object()
        .key("rate_input").string_value((c.mode==Mode::jaco||c.ablation=="no-prediction")?"last_observed":"holt_point")
        .key("weight").string_value(c.weight).key("ablation").string_value(c.ablation).key("final_read_depth").uint_value(r.final_depth)
        .key("final_notify").string_value(r.migration.final_kind==transport::Kind::shm?transport::name(r.final_notify):"kernel")
        .key("uncertainty_enabled").bool_value(c.mode==Mode::jaco_x&&c.ablation!="no-uncertainty")
        .key("candidate_evaluations").uint_value(r.candidate_evaluations)
        .key("correction_samples").uint_value(r.correction_samples).key("changes").uint_value(r.policy_changes).key("fallback_windows").uint_value(r.fallback_windows).end_object();
    j.key("file_io");if(r.file){const auto& f=*r.file;j.begin_object().key("configured_depth").uint_value(source.file_depth).key("bytes").uint_value(f.bytes).key("groups").uint_value(f.groups)
        .key("read_operations").uint_value(f.read_operations).key("largest_group").uint_value(f.largest_group).key("backend_end").string_value(f.ring_active?"ioring":"iocp")
        .key("ring_submit_calls").uint_value(f.ring_submit_calls).key("ring_reads_submitted").uint_value(f.ring_reads_submitted).key("ring_completions").uint_value(f.ring_completions)
        .key("ring_emulation").bool_value(f.ring_user_mode_emulation).key("iocp_completions").uint_value(f.iocp.completions).key("fallback_count").uint_value(f.fallback_count).key("fallback_reason").string_value(f.fallback_reason).end_object();}else j.null_value();
    j.key("app_buffer_peak_bytes").uint_value((std::max)(r.producer.buffer_peak,r.consumer.process.buffer_peak)).key("nt_syscalls").string_value("unavailable");
    build_json(j);j.end_object();return j.str();
}
std::string bench_error_json(const BenchConfig& c,const core::Error& e) {
    core::JsonWriter j;j.begin_object().key("schema").string_value("kernivex.bench.v1").key("status").string_value("error")
        .key("exit_code").int_value(e.exit_code()).key("error").string_value(e.to_string());config_json(j,c);
    j.key("integrity").begin_object().key("received").null_value().key("checksum_ok").bool_value(false).end_object();build_json(j);j.end_object();return j.str();
}
}
