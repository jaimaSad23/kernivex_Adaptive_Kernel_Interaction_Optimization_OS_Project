// KERNIVEX - high-resolution clock based on QueryPerformanceCounter (M02).
//
// Terms:
//   tick       one unit of the performance counter. On the author's laptop the
//              frequency is 10,000,000 ticks per second (1 tick = 100 ns).
//   frequency  ticks per second, from QueryPerformanceFrequency. Fixed at boot.
//
// Important: QPC RESOLUTION (100 ns here) says how finely time can be
// MEASURED. It says nothing about how precisely a thread can be WOKEN UP:
// a 1000 us waitable-timer wait measured 1033.7-2012.6 us in M01.
//
// Arithmetic rules:
//   * All durations are SIGNED 64-bit values. A negative duration (end before
//     start) stays negative; it is never turned into a huge unsigned number.
//   * Conversions never overflow silently: they return std::nullopt when the
//     result does not fit in std::int64_t or the frequency is invalid.
//   * To avoid both overflow and precision loss, ticks are split into whole
//     seconds and a remainder (q = ticks / f, r = ticks % f), and only the
//     remainder is multiplied before dividing. Results are truncated toward
//     zero (error below one output unit).
//   * Valid frequencies: 1 .. kMaxSupportedFrequency (about 9.2 GHz), the range
//     for which the remainder arithmetic provably fits in 64 bits.
#pragma once

#include <cstdint>
#include <optional>

namespace kernivex::core {

using QpcTicks = std::int64_t;

enum class TimeUnit { Nanoseconds, Microseconds, Milliseconds };

// Units per second for each TimeUnit (1e9, 1e6, 1e3).
[[nodiscard]] std::int64_t units_per_second(TimeUnit unit) noexcept;

inline constexpr std::int64_t kMaxSupportedFrequency = 9'223'372'036LL;

class QpcClock {
public:
    // Ticks per second. Queried once and cached. QueryPerformanceFrequency
    // cannot fail on Windows XP and later; if it ever reported <= 0 this
    // returns 0 and every conversion below returns std::nullopt.
    [[nodiscard]] static std::int64_t frequency() noexcept;

    // Current counter value.
    [[nodiscard]] static QpcTicks now() noexcept;

    // True when the cached frequency is usable for conversions.
    [[nodiscard]] static bool frequency_valid() noexcept;
};

// end - start, or nullopt if the subtraction would overflow. May be negative.
[[nodiscard]] std::optional<std::int64_t> elapsed_ticks(QpcTicks start, QpcTicks end) noexcept;

// Converts a signed tick count to `unit` using `frequency`.
[[nodiscard]] std::optional<std::int64_t> ticks_to(TimeUnit unit, std::int64_t ticks,
                                                   std::int64_t frequency) noexcept;

// Converts a signed duration in `unit` to ticks (truncated toward zero).
[[nodiscard]] std::optional<std::int64_t> duration_to_ticks(TimeUnit unit, std::int64_t value,
                                                            std::int64_t frequency) noexcept;

// Convenience wrappers using QpcClock::frequency().
[[nodiscard]] std::optional<std::int64_t> ticks_to_nanoseconds(std::int64_t ticks) noexcept;
[[nodiscard]] std::optional<std::int64_t> ticks_to_microseconds(std::int64_t ticks) noexcept;
[[nodiscard]] std::optional<std::int64_t> ticks_to_milliseconds(std::int64_t ticks) noexcept;

// For display only (double has ~15-16 significant digits); never use the
// result for further integer arithmetic.
[[nodiscard]] double ticks_to_microseconds_f64(std::int64_t ticks, std::int64_t frequency) noexcept;

// Measures elapsed time from construction (or restart()).
class Stopwatch {
public:
    Stopwatch() noexcept : start_(QpcClock::now()) {}
    void restart() noexcept { start_ = QpcClock::now(); }
    [[nodiscard]] QpcTicks start_ticks() const noexcept { return start_; }
    [[nodiscard]] std::optional<std::int64_t> elapsed_ticks() const noexcept;
    [[nodiscard]] std::optional<std::int64_t> elapsed(TimeUnit unit) const noexcept;

private:
    QpcTicks start_;
};

}  // namespace kernivex::core
