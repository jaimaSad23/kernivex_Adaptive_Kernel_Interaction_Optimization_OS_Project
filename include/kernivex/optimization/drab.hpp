#pragma once
#include <cstdint>
namespace kernivex::optimization {
// All durations in microseconds. P99 is from an observed consumer interval.
struct DrabSample {
    std::uint64_t count=0, p99_us=0, arrivals=0, elapsed_us=0, busy_us=0;
    bool queue_growing=false;
};
class Drab {
public:
    Drab(std::uint32_t max_batch,std::uint32_t max_wait_us,std::uint64_t deadline_us,
         std::uint64_t overshoot_us) noexcept;
    void observe(DrabSample s) noexcept;
    void observe_flush(std::uint64_t us) noexcept;
    [[nodiscard]] std::uint32_t batch() const noexcept { return batch_; }
    [[nodiscard]] std::uint32_t wait_us() const noexcept { return wait_; }
    // Remaining intentional wait for the oldest queued record. Never negative.
    [[nodiscard]] std::uint64_t remaining_wait(std::uint64_t age_us) const noexcept;
    [[nodiscard]] std::uint64_t flush_us() const noexcept { return flush_; }
private:
    std::uint32_t limit_, wait_limit_, batch_=1, wait_=0;
    std::uint64_t deadline_, overshoot_, flush_=100;
};
}
