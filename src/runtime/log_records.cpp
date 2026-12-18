#include "kernivex/runtime/log_records.hpp"
#include <algorithm>
#include <charconv>
#include <string_view>
namespace kernivex::runtime {
namespace {
constexpr std::array<std::string_view,4> names{"DEBUG","INFO","WARN","ERROR"};
std::string_view token(std::string_view& s) noexcept {
    auto start=s.find_first_not_of(" \t\r\n");
    if(start==s.npos) {s={};return {};}
    s.remove_prefix(start);auto end=s.find_first_of(" \t\r\n");
    if(end==s.npos) {auto t=s;s={};return t;}
    auto t=s.substr(0,end);s.remove_prefix(end);return t;
}
std::optional<std::uint64_t> number(std::string_view t) noexcept {
    if(t.empty()) return {};
    std::uint64_t n=0;auto r=std::from_chars(t.data(),t.data()+t.size(),n);
    if(r.ec!=std::errc{}||r.ptr!=t.data()+t.size()) return {};
    return n;
}
core::Error bad(const char* text) {return core::Error::kernivex("log summary",text,exit_code::kIntegrityFailure);}
}
void LogSummary::add(std::span<const std::uint8_t> p) noexcept {
    ++lines;bytes+=p.size();
    std::string_view s=p.empty()?std::string_view{}:std::string_view(reinterpret_cast<const char*>(p.data()),p.size());auto sev=token(s);
    const auto i=std::find(names.begin(),names.end(),sev);++severity[static_cast<std::size_t>(i-names.begin())];
    std::size_t code=500;std::optional<std::uint64_t> delay;
    bool code_seen=false,delay_seen=false;
    for(auto t=token(s);!t.empty();t=token(s)) {
        if(t.starts_with("status=")) { if(code_seen) {code=500;continue;}code_seen=true;auto n=number(t.substr(7));if(n&&*n>=100&&*n<=599)code=static_cast<std::size_t>(*n-100); }
        if(t.starts_with("latency_us=")) { if(delay_seen) {delay.reset();continue;}delay_seen=true;auto n=number(t.substr(11));if(n&&*n<=1000000000)delay=n; }
    }
    ++status[code];if(delay){++latency_count;latency_sum_us+=*delay;latency_max_us=std::max(latency_max_us,*delay);}
}
LogFeedback encode_log_summary(const LogSummary& r) noexcept {
    LogFeedback out{};std::size_t i=0;auto put=[&](std::uint64_t v){for(unsigned n=0;n<8;++n)out[i++]=static_cast<std::uint8_t>(v>>(8*n));};
    put(1);put(r.lines);put(r.bytes);put(r.latency_count);put(r.latency_sum_us);put(r.latency_max_us);
    for(auto v:r.severity)put(v);
    for(auto v:r.status)put(v);
    return out;
}
core::Result<LogSummary> decode_log_summary(std::span<const std::uint8_t> p) {
    if(p.size()!=LogFeedback{}.size())return bad("wrong size");
    std::size_t i=0;
    auto get=[&](){std::uint64_t v=0;for(unsigned n=0;n<8;++n)v|=std::uint64_t(p[i++])<<(8*n);return v;};
    if(get()!=1)return bad("wrong version");
    LogSummary r;
    r.lines=get();r.bytes=get();r.latency_count=get();r.latency_sum_us=get();r.latency_max_us=get();
    if(!r.lines||r.lines>max_log_lines||r.bytes<r.lines||r.bytes>r.lines*protocol::max_payload||r.latency_count>r.lines||r.latency_max_us>1000000000||r.latency_sum_us>r.latency_count*r.latency_max_us||r.latency_max_us>r.latency_sum_us||(!r.latency_count&&r.latency_max_us))return bad("invalid totals");
    std::uint64_t n=0;for(auto& v:r.severity){v=get();if(v>r.lines-n)return bad("severity overflow");n+=v;}if(n!=r.lines)return bad("severity mismatch");
    n=0;for(auto& v:r.status){v=get();if(v>r.lines-n)return bad("status overflow");n+=v;}if(n!=r.lines)return bad("status mismatch");return r;
}
std::string generated_log(std::uint64_t seed,std::uint64_t seq) {
    std::uint64_t x=seed+seq*0x9e3779b97f4a7c15ull;x=(x^(x>>30))*0xbf58476d1ce4e5b9ull;x=(x^(x>>27))*0x94d049bb133111ebull;x^=x>>31;
    const auto k=x%100;const char* sev=k<5?"ERROR":k<15?"WARN":k<25?"DEBUG":"INFO";
    const unsigned status=k<5?500:k<15?404:k<25?304:200;
    return std::string(sev)+" status="+std::to_string(status)+" latency_us="+std::to_string(10+x%50000)+" request="+std::to_string(seq)+"\n";
}
core::Error LogSplitter::too_long(){return core::Error::kernivex("log input","line exceeds 16344-byte payload limit (including newline)",exit_code::kUsageError);}
}
