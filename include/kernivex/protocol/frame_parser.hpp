#pragma once
#include "kernivex/memory/buffer_pool.hpp"
#include "kernivex/protocol/frame.hpp"
#include <optional>

namespace kernivex::protocol {
struct ParseStep {
    std::size_t consumed;
    // The payload remains valid until the next feed or parser destruction.
    std::optional<FrameView> frame;
};

// One parser per inbound byte stream. It owns a budgeted scratch slot.
// A data stream borrows its session's DataOrder, which must outlive the parser.
class FrameParser {
public:
    explicit FrameParser(memory::BufferLease scratch);  // control stream
    FrameParser(memory::BufferLease scratch, DataOrder& order);  // data stream
    FrameParser(FrameParser&&) = delete;
    // Supply the current committed epoch for a data stream. A control stream ignores it.
    // Each call consumes at most one frame. Resubmit any remaining input.
    core::Result<ParseStep> feed(std::span<const std::uint8_t> input, std::uint32_t epoch);
    core::Result<void> finish();  // EOF; an incomplete frame is an integrity failure
private:
    memory::BufferLease scratch_;
    DataOrder* order_ = nullptr;
    std::size_t filled_ = 0;
    std::size_t target_ = header_size;
    bool closed_ = false;
    std::optional<core::Error> failure_;
};
}
