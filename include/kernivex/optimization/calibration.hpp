#pragma once
#include "kernivex/transport/transport.hpp"
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
namespace kernivex::optimization {
struct CalibrationProfile {
    transport::Kind kind=transport::Kind::pipe;
    bool iocp=false;
    transport::Notify notify=transport::Notify::sleep_flag; // pipe/socket: canonical placeholder
    std::uint32_t size=0;
    double fixed_us=0,byte_us=0,cpu_us_per_message=0,calls_per_flush=0,notifications_per_flush=0;
    double memory_bytes=0,p99_us=0,reference_batch=0,measured_rate=0;
    std::uint32_t samples=0;
};
struct Prediction {
    bool feasible=false;
    double service_us=0,rho=0,latency_us=0,cpu_us=0,calls_per_message=0,notifications_per_message=0,memory_bytes=0;
    [[nodiscard]] double message_cost() const noexcept {return latency_us+cpu_us;} // CAMO scalar; J objective follows M16
};
struct CalibrationTable {
    std::string windows_build,compiler,build_type;
    std::uint32_t logical_processors=0;
    std::vector<std::uint32_t> seeds;
    std::vector<CalibrationProfile> profiles;
    [[nodiscard]] const CalibrationProfile* lookup(transport::Kind kind,bool iocp,transport::Notify notify,double size) const noexcept;
    [[nodiscard]] std::optional<Prediction> predict(transport::Kind kind,bool iocp,transport::Notify notify,
        double size,double batch,double wait_us,double rate,double rate_hi) const noexcept;
};
core::Result<CalibrationTable> parse_calibration(std::string_view json);
core::Result<CalibrationTable> load_calibration(const std::filesystem::path& path);
}
