#include "kernivex/optimization/drab.hpp"
#include <algorithm>
#include <cmath>
namespace kernivex::optimization {
Drab::Drab(std::uint32_t b,std::uint32_t w,std::uint64_t t,std::uint64_t o) noexcept
    :limit_(std::clamp(b,1u,128u)),wait_limit_(std::min(w,100000u)),deadline_(std::min<std::uint64_t>(t,10000000)),overshoot_(std::min<std::uint64_t>(o,10000000)) {
    if(deadline_) wait_limit_=static_cast<std::uint32_t>(std::min<std::uint64_t>(wait_limit_,deadline_/2));
}
void Drab::observe_flush(std::uint64_t us) noexcept { flush_=(flush_*7+std::min<std::uint64_t>(us,10000000)+7)/8; }
void Drab::observe(DrabSample s) noexcept {
    if(!s.count||!s.elapsed_us) {wait_=0;return;}
    const auto t=deadline_?deadline_:1000;
    if(s.p99_us>t*9/10) {batch_=std::max(1u,batch_/2);wait_/=2;}
    else if(s.p99_us<t*8/10&&(s.queue_growing||s.busy_us>=s.elapsed_us/2)&&s.arrivals) {
        batch_=std::min(limit_,batch_+std::max(1u,batch_/8));
        const double fill=std::ceil(double(batch_-1)*double(s.elapsed_us)/double(s.arrivals));
        wait_=static_cast<std::uint32_t>(std::min<double>(wait_limit_,std::max<double>(wait_,fill)));
    }
}
std::uint64_t Drab::remaining_wait(std::uint64_t age) const noexcept {
    // Timer overshoot is a measured margin, not a hard scheduling guarantee.
    std::uint64_t cap=wait_;
    if(deadline_) {const auto guard=flush_+overshoot_+50;cap=std::min(cap,deadline_>guard?deadline_-guard:0);}
    return cap>age?cap-age:0;
}
}
