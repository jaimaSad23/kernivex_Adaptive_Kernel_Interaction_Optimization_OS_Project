#pragma once
#include "kernivex/memory/budget.hpp"
#include "kernivex/protocol/frame.hpp"
#include <chrono>
#include <memory>
#include <span>

namespace kernivex::memory {
enum class Flow { ok, would_block, timeout, closed, invalid };
using Deadline = std::chrono::steady_clock::time_point;
struct PoolState;

// A lease owns one slot exclusively. All borrowed spans expire on release or reuse.
class BufferLease {
    friend class BufferPool;
public:
    BufferLease() = default;
    BufferLease(BufferLease&& other) noexcept;
    BufferLease& operator=(BufferLease&& other) noexcept;
    ~BufferLease();
    explicit operator bool() const noexcept { return bool(state_); }
    [[nodiscard]] std::span<std::uint8_t> storage() noexcept;
    [[nodiscard]] std::span<const std::uint8_t> bytes() const noexcept;
    [[nodiscard]] bool set_size(std::size_t bytes) noexcept;
    void reset() noexcept;
private:
    std::shared_ptr<PoolState> state_;
    std::size_t slot_ = 0;
    std::size_t size_ = 0;
};

class BufferPool {
public:
    // Frame and batch slots are integral multiples of a full 16 KiB frame.
    // Invalid dimensions throw invalid_argument; insufficient capacity throws bad_alloc.
    BufferPool(const Budget& budget, std::size_t slots,
               std::size_t slot_bytes = protocol::max_frame);
    BufferPool(const BufferPool&) = delete;
    BufferPool& operator=(const BufferPool&) = delete;
    ~BufferPool();
    // Output must be empty. Empty optional deadline means immediate admission only.
    [[nodiscard]] Flow acquire(BufferLease& out, std::optional<Deadline> until = {});
    void close() noexcept;
private:
    std::shared_ptr<PoolState> state_;
};
}
