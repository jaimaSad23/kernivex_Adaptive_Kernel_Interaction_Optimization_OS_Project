#pragma once
#include <array>
#include <cstdint>
#include <cstddef>
#include <optional>
namespace kernivex::optimization {
inline constexpr std::size_t forecast_horizon=10, residual_capacity=64, residual_warmup=8;
struct Forecast {
    bool ready=false;
    double rate=0,lower=0,upper=0,error_q90=0,mean_size=0;
    std::array<double,forecast_horizon> rates{};
    bool operator==(const Forecast&) const = default;
};
struct ForecastStats {
    std::uint64_t observations=0,errors=0,coverage_samples=0,coverage_hits=0,shifts=0,invalid=0;
    double mean_absolute_error=0;
};
// Only past and current closed observations; prediction for t+H is scored at
// t+H, never when issued. Fixed-size storage: H pending forecasts, N residuals.
class Forecaster {
public:
    std::optional<Forecast> observe(double rate,double mean_size) noexcept;
    [[nodiscard]] const ForecastStats& stats() const noexcept {return stats_;}
private:
    struct Pending {double center=0,lo=0,hi=0;bool valid=false,ready=false;};
    std::array<Pending,forecast_horizon> pending_{};
    std::array<double,residual_capacity> residuals_{};
    std::size_t residual_count_=0,residual_next_=0,next_=0;
    double level_=0,trend_=0,size_=0,shift_floor_=0;
    unsigned large_errors_=0,boost_=0;
    ForecastStats stats_{};
    double quantile() const noexcept;
};
}
