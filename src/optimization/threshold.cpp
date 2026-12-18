#include "kernivex/optimization/threshold.hpp"
namespace kernivex::optimization {
std::optional<transport::Kind> Threshold::observe(transport::Kind current,std::uint64_t offered,
    std::uint64_t elapsed_us) noexcept {
    using transport::Kind;
    if(!elapsed_us||start_==Kind::shm) {reset();return {};}
    const double rate=static_cast<double>(offered)*1e6/static_cast<double>(elapsed_us);
    if((current==start_&&rate>30000)||(current==Kind::shm&&rate<10000)) {
        if(++streak_==3) {reset();return current==Kind::shm?start_:Kind::shm;}
    } else reset();
    return {};
}
}
