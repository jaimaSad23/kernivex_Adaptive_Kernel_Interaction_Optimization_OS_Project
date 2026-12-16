#include "kernivex/memory/buffer_pool.hpp"
#include "kernivex/core/platform.hpp"
#include <condition_variable>
#include <limits>
#include <mutex>
#include <numeric>
#include <stdexcept>
#include <utility>
#include <vector>

namespace kernivex::memory {
namespace {
struct FreePages {
    void operator()(std::uint8_t* p) const noexcept { ::VirtualFree(p, 0, MEM_RELEASE); }
};
}
struct PoolState {
    PoolState(Budget::Reservation charge, std::size_t slots, std::size_t width)
        : reservation(std::move(charge)), slot_bytes(width),
          pages(static_cast<std::uint8_t*>(::VirtualAlloc(nullptr, slots * width,
              MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))), free_slots(slots) {
        if (!pages) throw std::bad_alloc();
        std::iota(free_slots.begin(), free_slots.end(), std::size_t{0});
    }
    // Reverse destruction order releases storage before returning the budget charge.
    Budget::Reservation reservation;
    const std::size_t slot_bytes;
    std::unique_ptr<std::uint8_t, FreePages> pages;
    std::vector<std::size_t> free_slots;
    std::mutex lock;
    std::condition_variable available;
    bool closed = false;
};
BufferPool::BufferPool(const Budget& budget, std::size_t slots, std::size_t slot_bytes) {
    if (slots == 0 || slot_bytes == 0 || slot_bytes % protocol::max_frame != 0 ||
        slots > std::numeric_limits<std::size_t>::max() / slot_bytes)
        throw std::invalid_argument("invalid pool dimensions");
    auto charge = budget.reserve(slots * slot_bytes);
    if (!charge) throw std::bad_alloc();
    state_ = std::make_shared<PoolState>(std::move(*charge), slots, slot_bytes);
}
BufferPool::~BufferPool() { close(); }
void BufferPool::close() noexcept {
    {
        std::lock_guard guard(state_->lock);
        state_->closed = true;
    }
    state_->available.notify_all();
}
Flow BufferPool::acquire(BufferLease& out, std::optional<Deadline> until) {
    if (out) return Flow::invalid;
    std::unique_lock guard(state_->lock);
    auto ready = [&] { return state_->closed || !state_->free_slots.empty(); };
    if (!ready()) {
        if (!until) return Flow::would_block;
        if (!state_->available.wait_until(guard, *until, ready)) return Flow::timeout;
    }
    if (state_->closed) return Flow::closed;
    out.slot_ = state_->free_slots.back();
    state_->free_slots.pop_back();
    out.state_ = state_;
    return Flow::ok;
}
BufferLease::BufferLease(BufferLease&& other) noexcept { *this = std::move(other); }
BufferLease& BufferLease::operator=(BufferLease&& other) noexcept {
    if (this != &other) {
        reset();
        state_ = std::move(other.state_);
        slot_ = other.slot_;
        size_ = std::exchange(other.size_, 0);
    }
    return *this;
}
BufferLease::~BufferLease() { reset(); }
void BufferLease::reset() noexcept {
    if (!state_) return;
    auto state = std::move(state_);
    {
        std::lock_guard guard(state->lock);
        state->free_slots.push_back(slot_);  // capacity was reserved at construction
    }
    size_ = 0;
    state->available.notify_one();
}
std::span<std::uint8_t> BufferLease::storage() noexcept {
    if (!state_) return {};
    return {state_->pages.get() + slot_ * state_->slot_bytes, state_->slot_bytes};
}
std::span<const std::uint8_t> BufferLease::bytes() const noexcept {
    if (!state_) return {};
    return {state_->pages.get() + slot_ * state_->slot_bytes, size_};
}
bool BufferLease::set_size(std::size_t bytes) noexcept {
    if (!state_ || bytes > state_->slot_bytes) return false;
    size_ = bytes;
    return true;
}
}
