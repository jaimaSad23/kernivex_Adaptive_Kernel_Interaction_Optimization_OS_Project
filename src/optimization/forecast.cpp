#include "kernivex/optimization/forecast.hpp"
#include <algorithm>
#include <cmath>
namespace kernivex::optimization {
namespace {
constexpr double max_rate=1e9;
double bounded(double x) noexcept {return std::clamp(x,0.0,max_rate);}
}
double Forecaster::quantile() const noexcept {
    if(!residual_count_)return 0;
    auto sorted=residuals_;
    std::sort(sorted.begin(),sorted.begin()+static_cast<std::ptrdiff_t>(residual_count_));
    const auto rank=(9*residual_count_+9)/10; // nearest rank ceil(0.9*N)
    return sorted[rank-1];
}
std::optional<Forecast> Forecaster::observe(double rate,double mean_size) noexcept {
    if(!std::isfinite(rate)||rate<0||rate>max_rate||!std::isfinite(mean_size)||mean_size<1||mean_size>16344){
        ++stats_.invalid;return {};
    }
    const auto prior_q=quantile();const bool prior_ready=residual_count_>=residual_warmup;
    const auto due=pending_[next_];
    if(boost_)--boost_;
    bool shift=false;
    if(due.valid){
        const double error=std::abs(rate-due.center);
        ++stats_.errors;
        stats_.mean_absolute_error+=(error-stats_.mean_absolute_error)/static_cast<double>(stats_.errors);
        if(due.ready){++stats_.coverage_samples;if(rate>=due.lo&&rate<=due.hi)++stats_.coverage_hits;}
        if(prior_ready&&error>3*prior_q){if(++large_errors_==2){shift=true;large_errors_=0;shift_floor_=error;boost_=static_cast<unsigned>(forecast_horizon);++stats_.shifts;}}
        else large_errors_=0;
        residuals_[residual_next_]=error;residual_next_=(residual_next_+1)%residuals_.size();
        if(residual_count_<residuals_.size())++residual_count_;
    }
    if(!stats_.observations){level_=rate;trend_=0;size_=mean_size;}
    else {
        const double previous=level_;
        level_=bounded(0.3*rate+0.7*(level_+trend_));
        trend_=std::clamp(0.1*(level_-previous)+0.9*trend_,-max_rate,max_rate);
        size_=0.2*mean_size+0.8*size_;
    }
    if(shift){level_=rate;trend_=0;}
    ++stats_.observations;
    Forecast f;f.ready=residual_count_>=residual_warmup;f.mean_size=size_;
    for(std::size_t h=0;h<f.rates.size();++h)f.rates[h]=bounded(level_+static_cast<double>(h+1)*trend_);
    f.rate=f.rates.back();f.error_q90=boost_?(std::max)(2.0*quantile(),shift_floor_):quantile();
    f.lower=(std::max)(0.0,f.rate-f.error_q90);f.upper=(std::min)(max_rate,f.rate+f.error_q90);
    pending_[next_]={f.rate,f.lower,f.upper,true,f.ready};
    next_=(next_+1)%pending_.size();return f;
}
}
