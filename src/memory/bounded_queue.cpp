#include "kernivex/memory/bounded_queue.hpp"
#include <stdexcept>
#include <utility>

namespace kernivex::memory {
BoundedQueue::BoundedQueue(std::size_t capacity) : slots_(capacity) {
    if (capacity == 0) throw std::invalid_argument("queue capacity must be positive");
}
Flow BoundedQueue::push(BufferLease& item, std::optional<Deadline> until) {
    if (!item) return Flow::invalid;
    std::unique_lock guard(lock_);
    const auto ready = [&] { return closed_ || count_ < slots_.size(); };
    if (!ready()) {
        if (!until) return Flow::would_block;
        if (!writable_.wait_until(guard, *until, ready)) return Flow::timeout;
    }
    if (closed_) return Flow::closed;
    slots_[tail_] = std::move(item);
    tail_ = (tail_ + 1) % slots_.size();
    ++count_;
    guard.unlock();
    readable_.notify_one();
    return Flow::ok;
}
Flow BoundedQueue::pop(BufferLease& out, std::optional<Deadline> until) {
    if (out) return Flow::invalid;
    std::unique_lock guard(lock_);
    const auto ready = [&] { return closed_ || count_ != 0; };
    if (!ready()) {
        if (!until) return Flow::would_block;
        if (!readable_.wait_until(guard, *until, ready)) return Flow::timeout;
    }
    if (count_ == 0) return Flow::closed;
    out = std::move(slots_[head_]);
    head_ = (head_ + 1) % slots_.size();
    --count_;
    guard.unlock();
    writable_.notify_one();
    return Flow::ok;
}
std::size_t BoundedQueue::size() const { std::lock_guard guard(lock_); return count_; }
void BoundedQueue::close() noexcept {
    {
        std::lock_guard guard(lock_);
        closed_ = true;
    }
    readable_.notify_all();
    writable_.notify_all();
}
}
