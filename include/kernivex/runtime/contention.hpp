#pragma once
// Controlled CPU and memory contention (proposal section 16).
//
// The load runs in a SEPARATE helper process (kernivex_load.exe) so that it does
// not distort the producer's own CPU/memory readings or the CPU deltas that CAMO
// measures around a migration. The helper is placed in a Job object with
// KILL_ON_JOB_CLOSE, so it can never outlive the benchmark, and it also stops
// itself after a hard time limit. No elevation and no priority boosting.
#include "kernivex/core/error.hpp"
#include "kernivex/core/handle.hpp"
#include <cstdint>
#include <memory>
#include <string>

namespace kernivex::runtime {
enum class ContentionKind { none, cpu, memory };
[[nodiscard]] const char* name(ContentionKind kind) noexcept;
[[nodiscard]] bool parse_contention(const std::string& text, ContentionKind& out) noexcept;
struct ContentionInfo {
    ContentionKind kind = ContentionKind::none;
    std::uint32_t threads = 0;         // helper threads at normal priority
    std::uint32_t mib_per_thread = 0;  // memory kind only
};
class ContentionLoad {
public:
    // kind == none returns nullptr. The helper stops itself after max_seconds.
    static core::Result<std::unique_ptr<ContentionLoad>> start(ContentionKind kind, std::uint32_t max_seconds);
    ~ContentionLoad() = default;
    ContentionLoad(const ContentionLoad&) = delete;
    ContentionLoad& operator=(const ContentionLoad&) = delete;
    [[nodiscard]] const ContentionInfo& info() const noexcept { return info_; }
    [[nodiscard]] bool running() const noexcept;
    [[nodiscard]] std::uint32_t pid() const noexcept { return pid_; }
private:
    ContentionLoad() = default;
    core::UniqueHandle job_, process_;
    ContentionInfo info_{};
    std::uint32_t pid_ = 0;
};
}
