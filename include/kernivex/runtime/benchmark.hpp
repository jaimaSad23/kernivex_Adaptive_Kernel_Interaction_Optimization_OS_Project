#pragma once
#include "kernivex/runtime/data_session.hpp"
#include "kernivex/workload/generator.hpp"
#include "kernivex/core/cli.hpp"
namespace kernivex::runtime {
enum class Mode { static_one, fixed, queue_adaptive };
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
struct BenchResult {
    MeasurementReport consumer{};
    telemetry::ProcessStats producer{};
    transport::Stats producer_counters{};
    telemetry::Latencies offer_lag{};
    std::uint64_t elapsed_ns=0, batches=0, largest_batch=0, largest_batch_bytes=0;
};
core::Result<BenchResult> run_benchmark(const BenchConfig& config);
std::string bench_json(const BenchConfig& config,const BenchResult& result);
std::string bench_error_json(const BenchConfig& config,const core::Error& error);
}
