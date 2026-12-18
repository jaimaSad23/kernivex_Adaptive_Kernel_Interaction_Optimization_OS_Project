#pragma once
#include <cstdint>
#include <optional>
#include "kernivex/transport/transport.hpp"
namespace kernivex::optimization {
// Three consecutive closed intervals; provisional constants until M15 calibration.
class Threshold {
public:
    explicit Threshold(transport::Kind start) : start_(start) {}
    std::optional<transport::Kind> observe(transport::Kind current, std::uint64_t offered,
        std::uint64_t elapsed_us) noexcept;
    void reset() noexcept { streak_=0; }
private:
    transport::Kind start_;
    unsigned streak_=0;
};
}
