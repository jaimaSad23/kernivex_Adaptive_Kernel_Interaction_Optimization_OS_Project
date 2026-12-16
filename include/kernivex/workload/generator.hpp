#pragma once
#include <cstdint>
#include <optional>
#include <string_view>
namespace kernivex::workload {
enum class Kind { steady, bursty, mixed, alternating, deadline, slow_consumer };
const char* name(Kind kind) noexcept;
std::optional<Kind> parse(std::string_view text) noexcept;
struct Arrival { std::int64_t offset_ns; std::uint32_t bytes; bool operator==(const Arrival&) const = default; };
// Deterministic, lazy offered-arrival schedule. Constant memory, two independent
// RNG streams for timing and size. Phase transitions are based on offered time.
class Generator {
public:
    Generator(Kind kind, std::uint64_t seed, std::uint32_t size) noexcept;
    Arrival next() noexcept;
private:
    std::uint64_t timing_, sizes_;
    Kind kind_;
    std::uint32_t size_;
    std::int64_t time_=0, phase_end_=0;
    bool high_=false;
    void advance_phase() noexcept;
};
}
