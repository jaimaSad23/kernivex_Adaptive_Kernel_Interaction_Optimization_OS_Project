#pragma once
#include <array>
#include <cstdint>
#include <cstddef>
namespace kernivex::telemetry {
struct Latencies {
    std::uint64_t count=0, p50=0, p95=0, p99=0, max=0;
    bool operator==(const Latencies&) const = default;
};
// Nanosecond upper-bound buckets, exact for small values and <=1% relative
// upward error thereafter. Fixed memory, no allocations per sample.
class Histogram {
public:
    static constexpr std::size_t buckets=4096;
    bool add(std::uint64_t ns) noexcept;
    [[nodiscard]] Latencies summary() const noexcept;
private:
    std::array<std::uint64_t,buckets> counts_{};
    std::uint64_t count_=0, max_=0;
    [[nodiscard]] std::uint64_t quantile(unsigned percent) const noexcept;
};
}
