#include "kernivex/protocol/frame_parser.hpp"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace kernivex::protocol {
FrameParser::FrameParser(memory::BufferLease scratch) : scratch_(std::move(scratch)) {
    if (scratch_.storage().size() < max_frame)
        throw std::invalid_argument("parser requires one full frame slot");
}
FrameParser::FrameParser(memory::BufferLease scratch, DataOrder& order)
    : FrameParser(std::move(scratch)) { order_ = &order; }

core::Result<ParseStep> FrameParser::feed(std::span<const std::uint8_t> input, std::uint32_t epoch) {
    if (failure_) return *failure_;
    if (closed_) return core::Error::kernivex("parser", "stream closed", exit_code::kRuntimeError);
    const auto channel = order_ ? Channel::data : Channel::control;
    auto storage = scratch_.storage();
    std::size_t consumed = 0;
    auto append = [&] {
        const auto n = std::min(target_ - filled_, input.size() - consumed);
        if (n) std::memmove(storage.data() + filled_, input.data() + consumed, n);
        filled_ += n;
        consumed += n;
    };
    // Bound the first copy to the header, then validate length before copying payload.
    if (filled_ < header_size) {
        append();
        if (filled_ < header_size) return ParseStep{consumed, {}};
        auto header = decode_header(channel, storage.first(header_size));
        if (!header) {
            failure_ = header.error();
            return *failure_;
        }
        target_ = header_size + header.value().length;
    }
    append();
    if (filled_ < target_) return ParseStep{consumed, {}};
    auto frame = decode(channel, storage.first(target_));
    if (!frame) {
        failure_ = frame.error();
        return *failure_;
    }
    if (order_) {
        auto accepted = order_->accept(frame.value().fields, epoch);
        if (!accepted) {
            failure_ = accepted.error();
            return *failure_;
        }
    }
    filled_ = 0;
    target_ = header_size;
    return ParseStep{consumed, frame.value()};
}
core::Result<void> FrameParser::finish() {
    closed_ = true;
    if (filled_ && !failure_) {
        failure_ = core::Error::kernivex("parser", "EOF within frame", exit_code::kIntegrityFailure);
    }
    if (failure_) return *failure_;
    return {};
}
}
