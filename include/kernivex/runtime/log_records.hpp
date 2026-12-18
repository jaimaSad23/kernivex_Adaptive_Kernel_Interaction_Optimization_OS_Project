#pragma once
#include "kernivex/protocol/frame.hpp"
#include <array>
#include <string>
#include <utility>
namespace kernivex::runtime {
inline constexpr std::uint64_t max_log_lines=5000000;
struct LogSummary {
    std::uint64_t lines=0, bytes=0, latency_count=0, latency_sum_us=0, latency_max_us=0;
    std::array<std::uint64_t,5> severity{}; // DEBUG, INFO, WARN, ERROR, unknown
    std::array<std::uint64_t,501> status{}; // 100..599, unknown at index 500
    void add(std::span<const std::uint8_t> line) noexcept;
    bool operator==(const LogSummary&) const = default;
};
using LogFeedback=std::array<std::uint8_t,(1+5+5+501)*8>;
LogFeedback encode_log_summary(const LogSummary&) noexcept;
core::Result<LogSummary> decode_log_summary(std::span<const std::uint8_t>);
std::string generated_log(std::uint64_t seed,std::uint64_t sequence);
// A single bounded line buffer; preserve original bytes, including LF and CRLF.
// Callback must consume the borrowed span before returning. Caller reserves
// max_payload bytes in its application buffer budget before creating splitter.
class LogSplitter {
public:
    template<class Emit> core::Result<void> feed(std::span<const std::uint8_t> bytes,Emit&& emit) {
        for(auto b:bytes) {
            if(size_==line_.size()) return too_long();
            line_[size_++]=b;
            if(b=='\n') { auto r=emit(std::span(line_).first(size_)); if(!r) return r.error(); size_=0; }
        }
        return {};
    }
    template<class Emit> core::Result<void> finish(Emit&& emit) {
        if(!size_) return {};
        auto r=emit(std::span(line_).first(size_));if(!r) return r.error();size_=0;return {};
    }
private:
    static core::Error too_long();
    std::array<std::uint8_t,protocol::max_payload> line_{};
    std::size_t size_=0;
};
}
