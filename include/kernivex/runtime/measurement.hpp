#pragma once
#include "kernivex/telemetry/histogram.hpp"
#include "kernivex/telemetry/process_stats.hpp"
#include "kernivex/transport/transport.hpp"
#include "kernivex/core/clock.hpp"
#include <stop_token>
namespace kernivex::runtime {
// Measured sessions extend the legacy 12-byte DATA_OFFER. Old transport tests
// still use the unextended offer and 16-byte final digest.
struct MeasurementConfig {
    std::uint64_t messages=100000;
    std::uint64_t deadline_us=1000;
    std::uint64_t consumer_delay_us=0;
    std::uint64_t timeout_s=120;
    bool iocp=false;
    bool log_records=false, variable_count=false, interval_feedback=false, migration=false;
    bool operator==(const MeasurementConfig&) const = default;
};
struct MeasurementReport {
    std::uint64_t count=0, checksum=0, payload_bytes=0, deadline_misses=0;
    telemetry::Latencies latency{};
    telemetry::ProcessStats process{};
    transport::Stats counters{};
    bool operator==(const MeasurementReport&) const = default;
};
using MeasuredOffer=std::array<std::uint8_t,60>;
struct IntervalReport {
    std::uint64_t total=0, count=0, p99_ns=0;
    bool operator==(const IntervalReport&) const = default;
};
using IntervalFeedback=std::array<std::uint8_t,32>;
IntervalFeedback encode_interval(IntervalReport report) noexcept;
core::Result<IntervalReport> decode_interval(std::span<const std::uint8_t> bytes);
// Ten 1 ms waitable-timer and condition-variable timeouts; maximum observed
// overshoot (rounded up), not a worst-case guarantee.
core::Result<std::uint64_t> calibrate_timer_overshoot(process::Deadline deadline);
using MeasuredFeedback=std::array<std::uint8_t,232>;
core::Result<MeasuredOffer> encode_measured_offer(transport::Offer offer, MeasurementConfig config);
core::Result<MeasurementConfig> decode_measured_config(std::span<const std::uint8_t> bytes);
MeasuredFeedback encode_measurement(const MeasurementReport& report) noexcept;
core::Result<MeasurementReport> decode_measurement(std::span<const std::uint8_t> bytes);
transport::Stats counter_sum(transport::Stats a,transport::Stats b) noexcept;
transport::Stats counter_delta(transport::Stats after,transport::Stats before) noexcept;
// Hybrid pacing. Short waits yield and recheck QPC, long waits sleep briefly.
// OS scheduling overshoot is measured, not assumed away.
core::Result<void> wait_until_qpc(core::QpcTicks target, process::Deadline deadline, std::stop_token stop = {});
core::Result<core::QpcTicks> qpc_add_ns(core::QpcTicks start, std::int64_t ns);
core::Error decode_peer_error(std::span<const std::uint8_t> payload);
}
