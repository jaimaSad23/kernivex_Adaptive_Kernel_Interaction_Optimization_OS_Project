// KERNIVEX - M02 tests: QPC clock arithmetic and cross-process QPC validation.
#include "test_framework.hpp"

#include "kernivex/core/clock.hpp"
#include "kernivex/core/handle.hpp"
#include "kernivex/core/text.hpp"

#include <cstdio>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

using kernivex::core::duration_to_ticks;
using kernivex::core::elapsed_ticks;
using kernivex::core::kMaxSupportedFrequency;
using kernivex::core::QpcClock;
using kernivex::core::ticks_to;
using kernivex::core::TimeUnit;

namespace {

constexpr std::int64_t kTenMegahertz = 10'000'000;  // the author's laptop
constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();

// Shared layout for the ping-pong test (offsets in bytes, 64-byte aligned).
constexpr DWORD kSharedSize = 4096;
constexpr std::size_t kRoundOffset = 0;
constexpr std::size_t kChildTicksOffset = 64;
constexpr DWORD kWaitMs = 5000;

}  // namespace

KX_TEST(unit_clock_conversions_exact) {
    KX_CHECK(ticks_to(TimeUnit::Nanoseconds, kTenMegahertz, kTenMegahertz) == 1'000'000'000);
    KX_CHECK(ticks_to(TimeUnit::Microseconds, kTenMegahertz, kTenMegahertz) == 1'000'000);
    KX_CHECK(ticks_to(TimeUnit::Milliseconds, kTenMegahertz, kTenMegahertz) == 1'000);
    KX_CHECK(ticks_to(TimeUnit::Nanoseconds, 1, kTenMegahertz) == 100);  // 1 tick = 100 ns
    KX_CHECK(ticks_to(TimeUnit::Microseconds, 1, kTenMegahertz) == 0);   // truncated
    KX_CHECK(ticks_to(TimeUnit::Microseconds, 12'345, kTenMegahertz) == 1'234);
    KX_CHECK(duration_to_ticks(TimeUnit::Microseconds, 1'000, kTenMegahertz) == 10'000);
    KX_CHECK(duration_to_ticks(TimeUnit::Milliseconds, 1, kTenMegahertz) == 10'000);
    KX_CHECK(duration_to_ticks(TimeUnit::Nanoseconds, 150, kTenMegahertz) == 1);
    // A frequency that does not divide evenly: precision is kept by the
    // remainder arithmetic (a naive ticks/frequency*1e9 would give 0).
    KX_CHECK(ticks_to(TimeUnit::Nanoseconds, 1, 3) == 333'333'333);
    KX_CHECK(ticks_to(TimeUnit::Nanoseconds, 4, 3) == 1'333'333'333);
    KX_CHECK(duration_to_ticks(TimeUnit::Nanoseconds, 1'000'000'000, 3) == 3);
    KX_CHECK(kernivex::core::units_per_second(TimeUnit::Milliseconds) == 1'000);
}

KX_TEST(unit_clock_negative_and_truncation) {
    // Negative durations stay negative and truncate toward zero.
    KX_CHECK(ticks_to(TimeUnit::Microseconds, -15, kTenMegahertz) == -1);
    KX_CHECK(ticks_to(TimeUnit::Nanoseconds, -1, kTenMegahertz) == -100);
    KX_CHECK(ticks_to(TimeUnit::Milliseconds, -10'000, kTenMegahertz) == -1);
    KX_CHECK(duration_to_ticks(TimeUnit::Microseconds, -1'000, kTenMegahertz) == -10'000);
    KX_CHECK(elapsed_ticks(100, 50) == -50);  // end before start: -50, never a huge unsigned value
    KX_CHECK(elapsed_ticks(50, 100) == 50);
    KX_CHECK(elapsed_ticks(-5, 5) == 10);
    KX_CHECK(ticks_to(TimeUnit::Nanoseconds, 0, kTenMegahertz) == 0);
}

KX_TEST(unit_clock_overflow_and_invalid_frequency) {
    // Results that cannot fit in int64 are reported, not wrapped.
    KX_CHECK(!ticks_to(TimeUnit::Nanoseconds, kMax, kTenMegahertz).has_value());
    KX_CHECK(!ticks_to(TimeUnit::Nanoseconds, kMin, kTenMegahertz).has_value());
    KX_CHECK(!duration_to_ticks(TimeUnit::Milliseconds, kMax, kTenMegahertz).has_value());
    // Large values that DO fit are converted exactly.
    KX_CHECK(ticks_to(TimeUnit::Milliseconds, kMax, kTenMegahertz) == 922'337'203'685'477LL);
    KX_CHECK(ticks_to(TimeUnit::Milliseconds, kMin, kTenMegahertz) == -922'337'203'685'477LL);
    // Invalid frequencies.
    KX_CHECK(!ticks_to(TimeUnit::Microseconds, 1, 0).has_value());
    KX_CHECK(!ticks_to(TimeUnit::Microseconds, 1, -10).has_value());
    KX_CHECK(!ticks_to(TimeUnit::Microseconds, 1, kMaxSupportedFrequency + 1).has_value());
    KX_CHECK(ticks_to(TimeUnit::Nanoseconds, kMaxSupportedFrequency - 1, kMaxSupportedFrequency).has_value());
    KX_CHECK(!duration_to_ticks(TimeUnit::Microseconds, 1, 0).has_value());
    // Subtraction overflow.
    KX_CHECK(!elapsed_ticks(kMin, kMax).has_value());
    KX_CHECK(!elapsed_ticks(kMax, kMin).has_value());
    KX_CHECK(!elapsed_ticks(-1, kMax).has_value());
    KX_CHECK(elapsed_ticks(0, kMax) == kMax);
    KX_CHECK(elapsed_ticks(kMin, -1) == kMax);
}

KX_TEST(os_clock_frequency_and_monotonic) {
    KX_CHECK(QpcClock::frequency_valid());
    const std::int64_t frequency = QpcClock::frequency();
    std::printf("  QPC frequency: %lld Hz\n", static_cast<long long>(frequency));
    std::int64_t previous = QpcClock::now();
    for (int index = 0; index < 20'000; ++index) {
        const std::int64_t now = QpcClock::now();
        KX_CHECK_MSG(now >= previous, "QPC went backwards in one thread");
        previous = now;
    }
    kernivex::core::Stopwatch watch;
    const auto elapsed = watch.elapsed(TimeUnit::Nanoseconds);
    KX_CHECK(elapsed.has_value() && *elapsed >= 0);
    // The double helper agrees with exact integer conversion to within 1 us.
    const std::int64_t sample = frequency * 3 + 12'345;
    const auto exact = kernivex::core::ticks_to_microseconds(sample);
    KX_CHECK(exact.has_value());
    const double approx = kernivex::core::ticks_to_microseconds_f64(sample, frequency);
    KX_CHECK(approx >= static_cast<double>(*exact) - 1.0 && approx <= static_cast<double>(*exact) + 1.0);
}

// ---------------------------------------------------------------------------
// Cross-process QPC ping-pong (diagnostic; not an IPC transport).
//
// Parent: t0 = QPC; signal "ping"; wait for "pong"; t2 = QPC.
// Child:  wait for "ping"; t1 = QPC; publish t1 in shared memory; signal "pong".
// Because each step causally follows the previous one, t0 <= t1 <= t2 must
// hold. Microsoft documents that QPC values from different threads may be
// ambiguous by +/-1 tick, so a 1-tick tolerance is allowed and counted.
// ---------------------------------------------------------------------------
int run_qpc_ping_pong_child(const std::vector<std::string>& arguments) {
    // arguments: --qpc-child <mapping> <ping> <pong> <rounds>
    if (arguments.size() != 5) {
        return 20;
    }
    const std::wstring mapping_name = kernivex::core::to_wide(arguments[1]);
    const std::wstring ping_name = kernivex::core::to_wide(arguments[2]);
    const std::wstring pong_name = kernivex::core::to_wide(arguments[3]);
    const long rounds = std::stol(arguments[4]);

    kernivex::core::UniqueHandle mapping(::OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, mapping_name.c_str()));
    kernivex::core::UniqueHandle ping(::OpenEventW(SYNCHRONIZE, FALSE, ping_name.c_str()));
    kernivex::core::UniqueHandle pong(::OpenEventW(EVENT_MODIFY_STATE, FALSE, pong_name.c_str()));
    if (!mapping.valid() || !ping.valid() || !pong.valid()) {
        return 21;
    }
    kernivex::core::MappedView view(::MapViewOfFile(mapping.get(), FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, kSharedSize),
                                    kSharedSize);
    if (!view.valid()) {
        return 22;
    }
    auto* round_slot = reinterpret_cast<volatile LONG64*>(view.bytes() + kRoundOffset);
    auto* ticks_slot = reinterpret_cast<volatile LONG64*>(view.bytes() + kChildTicksOffset);
    for (long round = 1; round <= rounds; ++round) {
        if (::WaitForSingleObject(ping.get(), kWaitMs) != WAIT_OBJECT_0) {
            return 23;
        }
        const std::int64_t t1 = QpcClock::now();
        ::InterlockedExchange64(ticks_slot, t1);
        ::InterlockedExchange64(round_slot, round);
        if (!::SetEvent(pong.get())) {
            return 24;
        }
    }
    return 0;
}

KX_TEST(os_qpc_cross_process_ping_pong) {
    constexpr long kRounds = 200;
    LARGE_INTEGER stamp{};
    ::QueryPerformanceCounter(&stamp);
    const std::wstring suffix = std::to_wstring(::GetCurrentProcessId()) + L"-" + std::to_wstring(stamp.QuadPart);
    const std::wstring mapping_name = L"Local\\kernivex-m02-qpc-map-" + suffix;
    const std::wstring ping_name = L"Local\\kernivex-m02-qpc-ping-" + suffix;
    const std::wstring pong_name = L"Local\\kernivex-m02-qpc-pong-" + suffix;

    kernivex::core::UniqueHandle mapping(
        ::CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, kSharedSize, mapping_name.c_str()));
    kernivex::core::UniqueHandle ping(::CreateEventW(nullptr, FALSE, FALSE, ping_name.c_str()));
    kernivex::core::UniqueHandle pong(::CreateEventW(nullptr, FALSE, FALSE, pong_name.c_str()));
    KX_CHECK(mapping.valid() && ping.valid() && pong.valid());
    kernivex::core::MappedView view(::MapViewOfFile(mapping.get(), FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, kSharedSize),
                                    kSharedSize);
    KX_CHECK(view.valid());
    auto* round_slot = reinterpret_cast<volatile LONG64*>(view.bytes() + kRoundOffset);
    auto* ticks_slot = reinterpret_cast<volatile LONG64*>(view.bytes() + kChildTicksOffset);

    // Start this test executable again as the child.
    wchar_t path[MAX_PATH * 4] = {};
    const DWORD path_length = ::GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    KX_CHECK(path_length > 0 && path_length < std::size(path));
    std::wstring command = L"\"" + std::wstring(path, path_length) + L"\" --qpc-child " + mapping_name + L" " +
                           ping_name + L" " + pong_name + L" " + std::to_wstring(kRounds);
    std::vector<wchar_t> command_buffer(command.begin(), command.end());
    command_buffer.push_back(L'\0');
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info{};
    KX_CHECK(::CreateProcessW(path, command_buffer.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                              nullptr, &startup, &info) != FALSE);
    kernivex::core::UniqueHandle process(info.hProcess);
    kernivex::core::UniqueHandle thread(info.hThread);

    long tolerated = 0;
    long exact = 0;
    std::string failure;
    for (long round = 1; round <= kRounds && failure.empty(); ++round) {
        const std::int64_t t0 = QpcClock::now();
        ::SetEvent(ping.get());
        HANDLE waits[2] = {pong.get(), process.get()};
        const DWORD waited = ::WaitForMultipleObjects(2, waits, FALSE, kWaitMs);
        const std::int64_t t2 = QpcClock::now();
        if (waited != WAIT_OBJECT_0) {
            failure = "child did not answer round " + std::to_string(round) + " (wait result " +
                      std::to_string(waited) + ")";
            break;
        }
        const LONG64 seen_round = ::InterlockedCompareExchange64(round_slot, 0, 0);
        const LONG64 t1 = ::InterlockedCompareExchange64(ticks_slot, 0, 0);
        if (seen_round != round) {
            failure = "round mismatch: expected " + std::to_string(round) + ", got " + std::to_string(seen_round);
            break;
        }
        if (t1 < t0 - 1 || t2 < t1 - 1) {
            failure = "ordering violated in round " + std::to_string(round) + ": t0=" + std::to_string(t0) +
                      " t1=" + std::to_string(t1) + " t2=" + std::to_string(t2);
            break;
        }
        if (t1 < t0 || t2 < t1) {
            ++tolerated;  // within the documented +/-1 tick ambiguity
        } else {
            ++exact;
        }
    }

    // Bounded cleanup of our own child.
    if (::WaitForSingleObject(process.get(), kWaitMs) != WAIT_OBJECT_0) {
        ::TerminateProcess(process.get(), 1);
        ::WaitForSingleObject(process.get(), 2000);
        if (failure.empty()) {
            failure = "child did not exit";
        }
    }
    DWORD exit_code = 0;
    ::GetExitCodeProcess(process.get(), &exit_code);
    std::printf("  rounds ordered exactly: %ld, within 1-tick tolerance: %ld, child exit code: %lu\n", exact,
                tolerated, static_cast<unsigned long>(exit_code));
    KX_CHECK_MSG(failure.empty(), failure);
    KX_CHECK_MSG(exit_code == 0, "child exit code " + std::to_string(exit_code));
    KX_CHECK(exact + tolerated == kRounds);
}
