// KERNIVEX - QueryPerformanceCounter and waitable-timer probes.
#include "probe_internal.hpp"

#include "kernivex/core/handle.hpp"

#include <algorithm>
#include <vector>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
// Documented value (Windows 10 version 1803 and later); defined here only in
// case an older SDK header does not provide it.
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace kernivex::telemetry {

using core::UniqueHandle;
using namespace detail;

// ---------------------------------------------------------------------------
// QPC: frequency, monotonic readings, smallest observed tick-to-tick step.
// ---------------------------------------------------------------------------
ProbeResult probe_qpc() {
    ProbeResult result = make_result("qpc", "High-resolution clock (QueryPerformanceCounter)");

    LARGE_INTEGER frequency{};
    if (!::QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0) {
        set_failed(result, "QueryPerformanceFrequency", ::GetLastError());
        return result;
    }
    result.facts.push_back(ProbeFact::i64("frequency_hz", frequency.QuadPart));
    result.facts.push_back(
        ProbeFact::f64("tick_ns", 1.0e9 / static_cast<double>(frequency.QuadPart)));

    constexpr int kSamples = 100000;
    LARGE_INTEGER previous{};
    if (!::QueryPerformanceCounter(&previous)) {
        set_failed(result, "QueryPerformanceCounter", ::GetLastError());
        return result;
    }
    const std::int64_t first = previous.QuadPart;
    std::int64_t smallest_step = 0;
    int backwards = 0;
    for (int index = 0; index < kSamples; ++index) {
        LARGE_INTEGER now{};
        ::QueryPerformanceCounter(&now);
        const std::int64_t step = now.QuadPart - previous.QuadPart;
        if (step < 0) {
            ++backwards;
        } else if (step > 0 && (smallest_step == 0 || step < smallest_step)) {
            smallest_step = step;
        }
        previous = now;
    }
    const std::int64_t span = previous.QuadPart - first;
    const double span_us = static_cast<double>(span) * 1.0e6 / static_cast<double>(frequency.QuadPart);
    const double call_ns = span_us * 1000.0 / kSamples;

    result.facts.push_back(ProbeFact::i64("samples", kSamples));
    result.facts.push_back(ProbeFact::i64("backwards_steps", backwards));
    result.facts.push_back(ProbeFact::f64(
        "smallest_observed_step_ns",
        static_cast<double>(smallest_step) * 1.0e9 / static_cast<double>(frequency.QuadPart)));
    result.facts.push_back(ProbeFact::f64("average_call_ns", call_ns));

    if (backwards != 0) {
        set_failed_message(result, "QueryPerformanceCounter went backwards " +
                                       std::to_string(backwards) + " times");
        return result;
    }
    if (smallest_step == 0) {
        set_failed_message(result, "QueryPerformanceCounter never advanced during 100000 readings");
        return result;
    }
    set_supported(result, "frequency " + std::to_string(frequency.QuadPart) +
                               " Hz; 100000 readings, never went backwards");
    return result;
}

// ---------------------------------------------------------------------------
// Waitable timer: prefer the high-resolution flag, fall back to a normal timer,
// then measure ten 1 ms relative waits with QPC.
// ---------------------------------------------------------------------------
ProbeResult probe_waitable_timer() {
    ProbeResult result = make_result("waitable_timer", "Waitable timer (CreateWaitableTimerExW)");

    bool high_resolution = true;
    DWORD high_resolution_error = 0;
    UniqueHandle timer(::CreateWaitableTimerExW(nullptr, nullptr,
                                                CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                                TIMER_ALL_ACCESS));
    if (!timer) {
        high_resolution = false;
        high_resolution_error = ::GetLastError();
        timer.reset(::CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS));
        if (!timer) {
            set_failed(result, "CreateWaitableTimerExW", ::GetLastError());
            return result;
        }
    }
    result.facts.push_back(ProbeFact::flag("high_resolution", high_resolution));
    if (!high_resolution) {
        result.facts.push_back(ProbeFact::u64("high_resolution_error", high_resolution_error));
    }

    constexpr int kWaits = 10;
    constexpr LONGLONG kRequestMicroseconds = 1000;
    std::vector<double> measured_us;
    measured_us.reserve(kWaits);
    const std::int64_t frequency = qpc_frequency();

    for (int index = 0; index < kWaits; ++index) {
        LARGE_INTEGER due{};
        due.QuadPart = -(kRequestMicroseconds * 10);  // negative = relative, in 100 ns units
        const std::int64_t start = qpc_now();
        if (!::SetWaitableTimer(timer.get(), &due, 0, nullptr, nullptr, FALSE)) {
            set_failed(result, "SetWaitableTimer", ::GetLastError());
            return result;
        }
        const DWORD wait = ::WaitForSingleObject(timer.get(), kShortWaitMs);
        const std::int64_t end = qpc_now();
        if (wait != WAIT_OBJECT_0) {
            ::CancelWaitableTimer(timer.get());
            set_failed(result, "WaitForSingleObject on the timer",
                       wait == WAIT_FAILED ? ::GetLastError() : wait);
            return result;
        }
        measured_us.push_back(static_cast<double>(end - start) * 1.0e6 /
                              static_cast<double>(frequency));
    }

    std::sort(measured_us.begin(), measured_us.end());
    const double minimum = measured_us.front();
    const double median = (measured_us[kWaits / 2 - 1] + measured_us[kWaits / 2]) / 2.0;
    const double maximum = measured_us.back();
    result.facts.push_back(ProbeFact::i64("requested_us", kRequestMicroseconds));
    result.facts.push_back(ProbeFact::f64("measured_min_us", minimum));
    result.facts.push_back(ProbeFact::f64("measured_median_us", median));
    result.facts.push_back(ProbeFact::f64("measured_max_us", maximum));

    set_supported(result, std::string(high_resolution ? "high-resolution" : "standard") +
                              " timer; ten 1000 us waits all fired (median " +
                              std::to_string(static_cast<long long>(median)) + " us)");
    return result;
}

}  // namespace kernivex::telemetry
