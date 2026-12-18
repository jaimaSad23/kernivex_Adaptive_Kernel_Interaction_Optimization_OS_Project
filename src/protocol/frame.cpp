#include "kernivex/protocol/frame.hpp"
#include "kernivex/protocol/crc32.hpp"
#include <cstring>
#include <limits>

namespace kernivex::protocol {
namespace {
constexpr std::uint32_t magic = 0x58564e4bu;
bool valid_type(Channel channel, Type type) {
    if (channel == Channel::data) return (type >= Type::data && type <= Type::end_of_stream) || type == Type::sample_mark || type == Type::migration_mark;
    return channel == Channel::control && type >= Type::hello && type <= Type::data_ready;
}
core::Error invalid(const char* detail) {
    return core::Error::kernivex("frame", detail, exit_code::kIntegrityFailure);
}
template<class T>
void put(std::span<std::uint8_t> bytes, std::size_t offset, T value) {
    for (std::size_t i = 0; i < sizeof(T); ++i) {
        bytes[offset + i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
}
template<class T>
T get(std::span<const std::uint8_t> bytes, std::size_t offset) {
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i) {
        value |= static_cast<std::uint64_t>(bytes[offset + i]) << (8 * i);
    }
    return static_cast<T>(value);
}
}
namespace {
core::Result<void> validate_fields(Channel channel, const Fields& fields, std::size_t payload_size) {
    if (!valid_type(channel, fields.type)) return invalid("unknown type for channel");
    if (payload_size > max_payload) return invalid("payload exceeds limit");
    if (channel == Channel::data && fields.epoch == 0) return invalid("zero data-channel epoch");
    if (fields.type == Type::data && fields.sequence == 0) return invalid("zero DATA sequence");
    return {};
}
void fill_header(std::span<std::uint8_t> output, const Fields& fields, std::size_t length, std::uint32_t checksum) {
    put(output, 0, magic);
    output[4] = 1;
    output[5] = header_size;
    put(output, 6, static_cast<std::uint16_t>(fields.type));
    put(output, 8, std::uint32_t{0});
    put(output, 12, fields.epoch);
    put(output, 16, fields.sequence);
    put(output, 24, fields.enqueue_qpc);
    put(output, 32, static_cast<std::uint32_t>(length));
    put(output, 36, checksum);
}
}
core::Result<std::size_t> encode(Channel channel, Fields fields,
    std::span<const std::uint8_t> payload, std::span<std::uint8_t> output) {
    auto valid = validate_fields(channel, fields, payload.size());
    if (!valid) return valid.error();
    const auto size = header_size + payload.size();
    if (output.size() < size) {
        return core::Error::kernivex("encode", "destination too small", exit_code::kUsageError);
    }
    const auto checksum = crc32(payload);
    // Move payload first so callers can frame data already in their pool slot.
    if (!payload.empty()) std::memmove(output.data() + header_size, payload.data(), payload.size());
    fill_header(output, fields, payload.size(), checksum);
    return size;
}
core::Result<std::size_t> encode_header(Channel channel, Fields fields,
    std::span<const std::uint8_t> payload, std::span<std::uint8_t> output) {
    auto valid = validate_fields(channel, fields, payload.size());
    if (!valid) return valid.error();
    if (output.size() < header_size) {
        return core::Error::kernivex("encode", "destination too small", exit_code::kUsageError);
    }
    fill_header(output, fields, payload.size(), crc32(payload));
    return header_size;
}
core::Result<Header> decode_header(Channel channel, std::span<const std::uint8_t> input) {
    if (input.size() < header_size) return invalid("truncated header");
    if (get<std::uint32_t>(input, 0) != magic) return invalid("bad magic");
    if (input[4] != 1) return invalid("unsupported version");
    if (input[5] != header_size) return invalid("bad header length");
    const auto type = static_cast<Type>(get<std::uint16_t>(input, 6));
    if (!valid_type(channel, type)) return invalid("unknown type for channel");
    if (get<std::uint32_t>(input, 8) != 0) return invalid("reserved bits set");
    const auto length = get<std::uint32_t>(input, 32);
    if (length > max_payload) return invalid("payload exceeds limit");
    return Header{{type, get<std::uint32_t>(input, 12), get<std::uint64_t>(input, 16),
        get<std::uint64_t>(input, 24)}, length, get<std::uint32_t>(input, 36)};
}
core::Result<FrameView> decode(Channel channel, std::span<const std::uint8_t> input) {
    auto header = decode_header(channel, input);
    if (!header) return header.error();
    const auto& h = header.value();
    if (input.size() != header_size + h.length) return invalid("frame size mismatch");
    const auto payload = input.subspan(header_size);
    if (crc32(payload) != h.checksum) return invalid("CRC mismatch");
    if (channel == Channel::data && h.fields.epoch == 0) return invalid("zero data-channel epoch");
    if (h.fields.type == Type::data && h.fields.sequence == 0) return invalid("zero DATA sequence");
    return FrameView{h.fields, payload};
}
core::Result<std::uint64_t> SequenceIds::next() {
    if (issued_ == std::numeric_limits<std::uint64_t>::max())
        return invalid("DATA sequence exhausted");
    return ++issued_;
}
core::Result<void> DataOrder::accept(const Fields& fields, std::uint32_t committed_epoch) {
    if (!valid_type(Channel::data, fields.type)) return invalid("expected data-channel type");
    if (committed_epoch == 0 || fields.epoch != committed_epoch) return invalid("wrong epoch");
    if (fields.type == Type::data) {
        if (last_ == std::numeric_limits<std::uint64_t>::max() || fields.sequence != last_ + 1)
            return invalid("unexpected DATA sequence");
        last_ = fields.sequence;
    } else if (fields.type == Type::drain_mark && fields.sequence != last_) {
        return invalid("wrong drain boundary");
    }
    return {};
}
}
