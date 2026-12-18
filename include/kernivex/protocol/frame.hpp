#pragma once
#include "kernivex/core/error.hpp"
#include <cstddef>
#include <cstdint>
#include <span>

namespace kernivex::protocol {
inline constexpr std::size_t header_size = 40;
inline constexpr std::size_t max_frame = 16 * 1024;
inline constexpr std::size_t max_payload = max_frame - header_size;
enum class Channel { data, control };
enum class Type : std::uint16_t {
    data = 1, auth, drain_mark, end_of_stream, sample_mark = 0x10, migration_mark = 0x11,
    hello = 0x100, hello_ack, feedback, migrate_propose, migrate_prepared,
    migrate_nack, drained, commit, commit_ack, abort, abort_ack, shutdown,
    shutdown_ack, error, data_offer, data_ready
};

struct Fields {
    Type type = Type::data;
    std::uint32_t epoch = 1;
    std::uint64_t sequence = 1;
    std::uint64_t enqueue_qpc = 0;
};
struct Header {
    Fields fields;
    std::uint32_t length;
    std::uint32_t checksum;
};
// The payload borrows the input storage. Keep the owner until the view is consumed.
struct FrameView {
    Fields fields;
    std::span<const std::uint8_t> payload;
};

core::Result<std::size_t> encode(Channel channel, Fields fields,
    std::span<const std::uint8_t> payload, std::span<std::uint8_t> output);
// Scatter/gather support: writes only the 40-byte header (CRC computed over the
// borrowed payload) into output, leaving the payload where it is. A sender then
// transmits {header, payload} as two buffers without copying the payload.
// Validation and bytes are identical to encode(); returns header_size.
core::Result<std::size_t> encode_header(Channel channel, Fields fields,
    std::span<const std::uint8_t> payload, std::span<std::uint8_t> output);
core::Result<Header> decode_header(Channel channel, std::span<const std::uint8_t> input);
core::Result<FrameView> decode(Channel channel, std::span<const std::uint8_t> input);

// Single producer. Issue once per logical message and retain the ID across retries.
class SequenceIds {
public:
    SequenceIds() = default;
    SequenceIds(const SequenceIds&) = delete;
    SequenceIds& operator=(const SequenceIds&) = delete;
    core::Result<std::uint64_t> next();
private:
    std::uint64_t issued_ = 0;
};

// One instance per ordered inbound data stream, retained across transport changes.
// The session supplies its committed epoch. Control traffic has separate semantics.
class DataOrder {
public:
    core::Result<void> accept(const Fields& fields, std::uint32_t committed_epoch);
    [[nodiscard]] std::uint64_t last() const noexcept { return last_; }
private:
    std::uint64_t last_ = 0;
};
}
