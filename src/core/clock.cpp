// KERNIVEX - QPC clock implementation (M02).
#include "kernivex/core/clock.hpp"

#include "kernivex/core/platform.hpp"

#include <limits>

namespace kernivex::core {

namespace {

constexpr std::int64_t kInt64Max = std::numeric_limits<std::int64_t>::max();
constexpr std::int64_t kInt64Min = std::numeric_limits<std::int64_t>::min();

bool frequency_usable(std::int64_t frequency) noexcept {
    return frequency > 0 && frequency <= kMaxSupportedFrequency;
}

// a * b for |a| <= limit / b with b > 0, checked.
std::optional<std::int64_t> checked_multiply(std::int64_t a, std::int64_t b) noexcept {
    // b is always positive here (units or frequency).
    if (a > 0 && a > kInt64Max / b) {
        return std::nullopt;
    }
    if (a < 0 && a < kInt64Min / b) {
        return std::nullopt;
    }
    return a * b;
}

std::optional<std::int64_t> checked_add(std::int64_t a, std::int64_t b) noexcept {
    if (b > 0 && a > kInt64Max - b) {
        return std::nullopt;
    }
    if (b < 0 && a < kInt64Min - b) {
        return std::nullopt;
    }
    return a + b;
}

// value * numerator / denominator, truncated toward zero, without overflow in
// the intermediate product. Requires numerator > 0, denominator > 0 and
// (denominator - 1) * numerator <= INT64_MAX (guaranteed by the callers).
std::optional<std::int64_t> scale(std::int64_t value, std::int64_t numerator,
                                  std::int64_t denominator) noexcept {
    const std::int64_t whole_part = value / denominator;  // truncates toward zero
    const std::int64_t remainder = value % denominator;   // same sign as value
    const std::optional<std::int64_t> whole = checked_multiply(whole_part, numerator);
    if (!whole) {
        return std::nullopt;
    }
    // |remainder| <= denominator - 1, so |remainder * numerator| fits.
    const std::int64_t fraction = remainder * numerator / denominator;
    return checked_add(*whole, fraction);
}

}  // namespace

std::int64_t units_per_second(TimeUnit unit) noexcept {
    switch (unit) {
        case TimeUnit::Nanoseconds: return 1'000'000'000LL;
        case TimeUnit::Microseconds: return 1'000'000LL;
        case TimeUnit::Milliseconds: return 1'000LL;
    }
    return 1'000'000'000LL;
}

std::int64_t QpcClock::frequency() noexcept {
    static const std::int64_t cached = [] {
        LARGE_INTEGER value{};
        if (!::QueryPerformanceFrequency(&value) || value.QuadPart <= 0) {
            return std::int64_t{0};
        }
        return static_cast<std::int64_t>(value.QuadPart);
    }();
    return cached;
}

QpcTicks QpcClock::now() noexcept {
    LARGE_INTEGER value{};
    ::QueryPerformanceCounter(&value);  // cannot fail on Windows XP and later
    return value.QuadPart;
}

bool QpcClock::frequency_valid() noexcept { return frequency_usable(frequency()); }

std::optional<std::int64_t> elapsed_ticks(QpcTicks start, QpcTicks end) noexcept {
    // end - start without signed overflow (which would be undefined behaviour).
    if (start < 0 && end > kInt64Max + start) {
        return std::nullopt;
    }
    if (start > 0 && end < kInt64Min + start) {
        return std::nullopt;
    }
    return end - start;
}

std::optional<std::int64_t> ticks_to(TimeUnit unit, std::int64_t ticks, std::int64_t frequency) noexcept {
    if (!frequency_usable(frequency)) {
        return std::nullopt;
    }
    // ticks * units / frequency. (frequency - 1) * units <= INT64_MAX because
    // frequency <= kMaxSupportedFrequency and units <= 1e9.
    return scale(ticks, units_per_second(unit), frequency);
}

std::optional<std::int64_t> duration_to_ticks(TimeUnit unit, std::int64_t value,
                                              std::int64_t frequency) noexcept {
    if (!frequency_usable(frequency)) {
        return std::nullopt;
    }
    // value * frequency / units. (units - 1) * frequency <= INT64_MAX for the
    // same reason as above.
    return scale(value, frequency, units_per_second(unit));
}

std::optional<std::int64_t> ticks_to_nanoseconds(std::int64_t ticks) noexcept {
    return ticks_to(TimeUnit::Nanoseconds, ticks, QpcClock::frequency());
}

std::optional<std::int64_t> ticks_to_microseconds(std::int64_t ticks) noexcept {
    return ticks_to(TimeUnit::Microseconds, ticks, QpcClock::frequency());
}

std::optional<std::int64_t> ticks_to_milliseconds(std::int64_t ticks) noexcept {
    return ticks_to(TimeUnit::Milliseconds, ticks, QpcClock::frequency());
}

double ticks_to_microseconds_f64(std::int64_t ticks, std::int64_t frequency) noexcept {
    if (!frequency_usable(frequency)) {
        return 0.0;
    }
    return static_cast<double>(ticks) * 1.0e6 / static_cast<double>(frequency);
}

std::optional<std::int64_t> Stopwatch::elapsed_ticks() const noexcept {
    return core::elapsed_ticks(start_, QpcClock::now());
}

std::optional<std::int64_t> Stopwatch::elapsed(TimeUnit unit) const noexcept {
    const std::optional<std::int64_t> ticks = elapsed_ticks();
    if (!ticks) {
        return std::nullopt;
    }
    return ticks_to(unit, *ticks, QpcClock::frequency());
}

}  // namespace kernivex::core
