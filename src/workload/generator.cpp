#include "kernivex/workload/generator.hpp"
#include <algorithm>
#include <cmath>
namespace kernivex::workload {
namespace {
std::uint64_t random(std::uint64_t& state) noexcept {
    auto z=(state+=0x9e3779b97f4a7c15ull);
    z=(z^(z>>30))*0xbf58476d1ce4e5b9ull;
    z=(z^(z>>27))*0x94d049bb133111ebull;
    return z^(z>>31);
}
double uniform(std::uint64_t& s) noexcept {
    // 52 random bits, strictly inside (0,1).
    return (static_cast<double>(random(s)>>12)+0.5)/4503599627370496.0;
}
}
const char* name(Kind k) noexcept {
    switch(k) {
    case Kind::steady:return "steady"; case Kind::bursty:return "bursty";
    case Kind::mixed:return "mixed"; case Kind::alternating:return "alternating";
    case Kind::deadline:return "deadline"; case Kind::slow_consumer:return "slow-consumer";
    } return "unknown";
}
std::optional<Kind> parse(std::string_view s) noexcept {
    for(auto k:{Kind::steady,Kind::bursty,Kind::mixed,Kind::alternating,Kind::deadline,Kind::slow_consumer})
        if(s==name(k)) return k;
    return {};
}
Generator::Generator(Kind k,std::uint64_t seed,std::uint32_t size) noexcept
    :timing_(seed),sizes_(seed^0xa0761d6478bd642full),kind_(k),size_(size) {
    if(k==Kind::bursty||k==Kind::alternating) { high_=k==Kind::alternating; advance_phase(); }
}
void Generator::advance_phase() noexcept {
    high_=!high_;
    if(kind_==Kind::alternating) phase_end_+=1'000'000'000;
    else {
        const auto base=high_?50'000'000:200'000'000;
        phase_end_+=static_cast<std::int64_t>(base*(0.9+0.2*uniform(timing_)));
    }
}
Arrival Generator::next() noexcept {
    for(;;) {
        double rate=20000;
        if(kind_==Kind::bursty) rate=high_?100000:1000;
        if(kind_==Kind::alternating) rate=high_?50000:2000;
        const auto gap=(std::max)(std::int64_t{1},static_cast<std::int64_t>(-std::log1p(-uniform(timing_))*1e9/rate));
        if(phase_end_ && time_+gap>=phase_end_) { time_=phase_end_; advance_phase(); continue; }
        time_+=gap; break;
    }
    auto bytes=size_;
    if(kind_==Kind::mixed) {
        auto u=uniform(sizes_);
        bytes=(std::min)(size_,u<0.4?64u:u<0.7?512u:u<0.9?4096u:size_);
    } else if(kind_==Kind::alternating&&!high_) bytes=64;
    return {time_,bytes};
}
}
