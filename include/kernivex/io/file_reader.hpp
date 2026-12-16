#pragma once
#include "kernivex/io/completion_port.hpp"
#include <filesystem>
#include <memory>
#include <string>

namespace kernivex::io {
enum class FileBackend { iocp, prefer_ring };
// Inputs are valid configured depth limits (1..16); elapsed is from a closed group.
constexpr std::uint32_t next_read_depth(std::uint32_t current,std::uint32_t limit,std::uint64_t elapsed_ns) noexcept {
    if(elapsed_ns>4'000'000) return current>1?current/2:1;
    if(elapsed_ns<2'000'000&&current<limit) return current+1;
    return current;
}
struct FileReadStats {
    std::uint64_t bytes=0, read_operations=0, groups=0, ring_submit_calls=0,
        ring_reads_submitted=0, ring_completions=0, fallback_count=0;
    std::uint32_t largest_group=0;
    bool ring_active=false, ring_user_mode_emulation=false;
    transport::Stats iocp{};
    std::string fallback_reason;
};
// File reader for M11. Up to 16 x 16 KiB reusable, budgeted bytes; one owner.
// On each call read independent offsets, retire all operations, then expose
// the contiguous data in offset order. Empty successful span denotes EOF.
// A returned view is valid only until the next read or destruction.
class FileReader {
public:
    static core::Result<std::unique_ptr<FileReader>> open(const std::filesystem::path& path,
        const memory::Budget& budget, FileBackend backend, std::uint32_t max_depth);
    ~FileReader();
    FileReader(const FileReader&)=delete;
    FileReader& operator=(const FileReader&)=delete;
    core::Result<std::span<const std::uint8_t>> read_next(std::uint32_t depth,process::Deadline deadline);
    // Causal AIMD over previous completed group's wall latency. Threshold is a
    // conservative file-stage tuning default, not a hard deadline guarantee.
    core::Result<std::span<const std::uint8_t>> read_next_adaptive(process::Deadline deadline);
    [[nodiscard]] const FileReadStats& stats() const noexcept;
    [[nodiscard]] std::uint32_t adaptive_depth() const noexcept;
private:
    struct Impl;
    explicit FileReader(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};
}
