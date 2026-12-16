#include "kernivex/memory/budget.hpp"
#include <algorithm>
#include <mutex>
#include <utility>

namespace kernivex::memory {
struct Budget::State {
    explicit State(std::size_t limit) : usage{limit, 0, 0} {}
    std::mutex lock;
    Usage usage;
};
Budget::Budget(std::size_t limit) : state_(std::make_shared<State>(limit)) {}
Budget::Reservation::Reservation(std::shared_ptr<State> state, std::size_t bytes) noexcept
    : state_(std::move(state)), bytes_(bytes) {}
Budget::Reservation::~Reservation() {
    if (state_) {
        std::lock_guard guard(state_->lock);
        state_->usage.current -= bytes_;
    }
}
std::optional<Budget::Reservation> Budget::reserve(std::size_t bytes) const {
    std::lock_guard guard(state_->lock);
    auto& [limit, current, peak] = state_->usage;
    if (bytes == 0 || bytes > limit - current) return std::nullopt;
    current += bytes;
    peak = std::max(peak, current);
    return Reservation(state_, bytes);
}
Budget::Usage Budget::usage() const {
    std::lock_guard guard(state_->lock);
    return state_->usage;
}
}
