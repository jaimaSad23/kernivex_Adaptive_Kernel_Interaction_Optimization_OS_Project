#include "kernivex/telemetry/histogram.hpp"
#include <algorithm>
#include <limits>
namespace kernivex::telemetry {
namespace {
const auto& bounds() noexcept {
    static const auto b=[] {
        std::array<std::uint64_t,Histogram::buckets> result{};
        for (std::size_t i=1;i<result.size();++i) {
            const auto prev=result[i-1];
            const auto step=(std::max)(std::uint64_t{1},prev/100);
            result[i]=prev+step; // 4096 buckets fit uint64, cover > 3600 seconds
        }
        return result;
    }();
    return b;
}
}
bool Histogram::add(std::uint64_t ns) noexcept {
    const auto& b=bounds();
    auto i=std::lower_bound(b.begin(),b.end(),ns);
    if (i==b.end() || count_==(std::numeric_limits<std::uint64_t>::max)()) return false;
    ++counts_[static_cast<std::size_t>(i-b.begin())];
    ++count_; max_=(std::max)(max_,ns); return true;
}
std::uint64_t Histogram::quantile(unsigned p) const noexcept {
    if (!count_) return 0;
    const auto rank=(count_/100)*p+((count_%100)*p+99)/100;
    std::uint64_t n=0;
    for (std::size_t i=0;i<counts_.size();++i) {
        n+=counts_[i];
        if(n>=rank) return (std::min)(bounds()[i],max_);
    }
    return max_;
}
Latencies Histogram::summary() const noexcept { return {count_,quantile(50),quantile(95),quantile(99),max_}; }
}
