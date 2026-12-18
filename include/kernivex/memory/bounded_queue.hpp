#pragma once
#include "kernivex/memory/buffer_pool.hpp"
#include <condition_variable>
#include <mutex>
#include <vector>

namespace kernivex::memory {
// Fixed ring of owning descriptors, usable by multiple producers.
// Close, then join callers before destroying the queue (or its pool facade).
class BoundedQueue {
public:
    explicit BoundedQueue(std::size_t capacity = 4096);
    [[nodiscard]] Flow push(BufferLease& item, std::optional<Deadline> until = {});
    [[nodiscard]] Flow pop(BufferLease& out, std::optional<Deadline> until = {});
    [[nodiscard]] std::size_t size() const;
    void close() noexcept;
private:
    std::vector<BufferLease> slots_;
    std::size_t head_ = 0, tail_ = 0, count_ = 0;
    mutable std::mutex lock_;
    std::condition_variable readable_, writable_;
    bool closed_ = false;
};
}
