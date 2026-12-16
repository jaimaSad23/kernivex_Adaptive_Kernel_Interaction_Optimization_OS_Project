#pragma once
#include <cstddef>
#include <memory>
#include <optional>

namespace kernivex::memory {
// Share one ledger between all buffer owners in a process.
class Budget {
    struct State;
public:
    static constexpr std::size_t default_limit = 32 * 1024 * 1024;
    struct Usage { std::size_t limit, current, peak; };
    class Reservation {
        friend class Budget;
    public:
        Reservation(Reservation&&) noexcept = default;
        Reservation& operator=(Reservation&&) = delete;
        ~Reservation();
    private:
        Reservation(std::shared_ptr<State> state, std::size_t bytes) noexcept;
        std::shared_ptr<State> state_;
        std::size_t bytes_;
    };
    explicit Budget(std::size_t limit = default_limit);
    [[nodiscard]] std::optional<Reservation> reserve(std::size_t bytes) const;
    [[nodiscard]] Usage usage() const;
private:
    std::shared_ptr<State> state_;
};
}
