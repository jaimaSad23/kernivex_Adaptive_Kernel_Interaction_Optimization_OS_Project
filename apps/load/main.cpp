// KERNIVEX controlled contention helper (proposal section 16).
//   kernivex_load.exe cpu|memory THREADS SECONDS MIB_PER_THREAD
// cpu:    THREADS busy loops (integer arithmetic) at normal priority.
// memory: THREADS threads, each streaming a private MIB_PER_THREAD buffer with a
//         pseudo-random cache-line stride (defeats the prefetcher, uses memory bandwidth).
// Stops by itself after SECONDS. Started only by the benchmark inside a Job object.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cwchar>
#include <thread>
#include <vector>

namespace {
std::atomic<std::uint64_t> sink{0};
bool number(const wchar_t* text, unsigned long low, unsigned long high, unsigned long& out) {
    wchar_t* end = nullptr;
    const unsigned long v = std::wcstoul(text, &end, 10);
    if (!text[0] || *end || v < low || v > high) return false;
    out = v;
    return true;
}
void cpu_loop(std::chrono::steady_clock::time_point until) {
    std::uint64_t x = 0x9e3779b97f4a7c15ull;
    while (std::chrono::steady_clock::now() < until) {
        for (int i = 0; i < (1 << 16); ++i) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; }
        sink.fetch_add(x & 1, std::memory_order_relaxed);
    }
}
void memory_loop(std::chrono::steady_clock::time_point until, std::size_t bytes) {
    std::vector<std::uint8_t> buffer(bytes, 1);
    const std::size_t lines = bytes / 64;
    std::uint64_t index = 1, total = 0;
    while (std::chrono::steady_clock::now() < until) {
        for (int i = 0; i < (1 << 16); ++i) {
            index = (index * 6364136223846793005ull + 1442695040888963407ull);
            auto& cell = buffer[(index >> 20) % lines * 64];
            cell = static_cast<std::uint8_t>(cell + 1);
            total += cell;
        }
    }
    sink.fetch_add(total, std::memory_order_relaxed);
}
}
int wmain(int argc, wchar_t* argv[]) {
    unsigned long threads = 0, seconds = 0, mib = 0;
    if (argc != 5 || (std::wcscmp(argv[1], L"cpu") != 0 && std::wcscmp(argv[1], L"memory") != 0) ||
        !number(argv[2], 1, 64, threads) || !number(argv[3], 1, 7200, seconds) || !number(argv[4], 1, 64, mib))
        return 2;
    const bool memory = std::wcscmp(argv[1], L"memory") == 0;
    if (threads * mib > 256 && memory) return 2; // hard safety cap on helper memory
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    std::vector<std::thread> pool;
    for (unsigned long i = 0; i < threads; ++i) {
        if (memory) pool.emplace_back(memory_loop, until, static_cast<std::size_t>(mib) << 20);
        else pool.emplace_back(cpu_loop, until);
    }
    for (auto& t : pool) t.join();
    return 0;
}
