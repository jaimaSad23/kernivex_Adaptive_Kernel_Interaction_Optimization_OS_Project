#pragma once
#include "kernivex/runtime/data_session.hpp"
#include "kernivex/workload/generator.hpp"
#include "kernivex/core/cli.hpp"
#include "kernivex/io/file_reader.hpp"
#include "kernivex/runtime/log_records.hpp"
namespace kernivex::runtime {
enum class Mode { static_one, fixed, queue_adaptive, drab };
const char* name(Mode m) noexcept;
inline constexpr std::size_t batch_byte_cap=64*1024;
inline constexpr std::size_t benchmark_queue_capacity=256;
inline constexpr std::size_t benchmark_pool_slots=512;
struct BenchConfig {
    Mode mode=Mode::static_one;
    transport::Kind kind=transport::Kind::pipe;
    workload::Kind workload=workload::Kind::steady;
    MeasurementConfig measurement{};
    std::uint32_t size=256, batch=1, max_wait_us=0;
    std::uint64_t seed=1;
    transport::Notify notify=transport::Notify::sleep_flag;
};
core::Result<BenchConfig> parse_bench_config(const core::CliParseResult& args);
struct DemoSource {
    std::optional<std::filesystem::path> input;
    std::uint64_t generated_lines=200000;
    io::FileBackend file_backend=io::FileBackend::prefer_ring;
    std::uint32_t file_depth=8;
};
struct BenchResult {
    MeasurementReport consumer{};
    telemetry::ProcessStats producer{};
    transport::Stats producer_counters{};
    telemetry::Latencies offer_lag{};
    std::uint64_t elapsed_ns=0, batches=0, largest_batch=0, largest_batch_bytes=0;
    std::uint64_t decisions=0, controller_ns=0, feedback_ns=0, timer_overshoot_us=0, deadline_guard_flushes=0;
    std::uint32_t final_batch=1, final_wait_us=0;
    std::optional<LogSummary> logs;
    std::optional<io::FileReadStats> file;
};
core::Result<BenchResult> run_benchmark(const BenchConfig& config);
core::Result<BenchResult> run_demo(const BenchConfig& config,const DemoSource& source);
std::string demo_json(const BenchConfig& config,const DemoSource& source,const BenchResult& result);
std::string bench_json(const BenchConfig& config,const BenchResult& result);
std::string bench_error_json(const BenchConfig& config,const core::Error& error);
}
