#include "test_framework.hpp"
#include "kernivex/protocol/crc32.hpp"
#include "kernivex/protocol/frame_parser.hpp"
#include <algorithm>
#include <array>
#include <vector>

using namespace kernivex;
using namespace kernivex::protocol;

namespace {
using Bytes = std::vector<std::uint8_t>;
constexpr std::array<std::uint8_t, 9> digits{'1','2','3','4','5','6','7','8','9'};
Bytes wire(Fields fields = {}, std::span<const std::uint8_t> payload = digits,
           Channel channel = Channel::data) {
    Bytes result(header_size + payload.size());
    KX_CHECK(encode(channel, fields, payload, result));
    return result;
}
memory::BufferLease slot(memory::BufferPool& pool) {
    memory::BufferLease result;
    KX_CHECK(pool.acquire(result) == memory::Flow::ok);
    return result;
}
template<class T>
void rejects(const core::Result<T>& result, const char* detail) {
    KX_CHECK(!result);
    KX_CHECK(result.error().exit_code() == exit_code::kIntegrityFailure);
    KX_CHECK(result.error().detail() == detail);
}
}

KX_TEST(m03_crc_known_answers) {
    KX_CHECK(crc32({}) == 0);
    KX_CHECK(crc32(digits) == 0xcbf43926u);
    std::array<std::uint8_t, 256> binary{};
    for (std::size_t i = 0; i < binary.size(); ++i) binary[i] = static_cast<std::uint8_t>(i);
    KX_CHECK(crc32(binary) == 0x29058c73u);
}

KX_TEST(m03_wire_golden_header) {
    const Fields fields{Type::data, 0x04030201, 0x8877665544332211ull, 0xffeeddccbbaa9988ull};
    const std::array<std::uint8_t, 40> golden{
        0x4b,0x4e,0x56,0x58,1,40,1,0,0,0,0,0,1,2,3,4,
        0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,
        0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff,9,0,0,0,0x26,0x39,0xf4,0xcb};
    const auto bytes = wire(fields);
    KX_CHECK(std::equal(golden.begin(), golden.end(), bytes.begin()));
    const auto frame = decode(Channel::data, bytes);
    KX_CHECK(frame && frame.value().fields.epoch == fields.epoch);
    KX_CHECK(frame.value().fields.sequence == fields.sequence);
    KX_CHECK(frame.value().fields.enqueue_qpc == fields.enqueue_qpc);
    KX_CHECK(std::ranges::equal(frame.value().payload, digits));
}

KX_TEST(m03_wire_payload_bounds) {
    const Bytes payload(max_payload, 0x9d);
    auto bytes = wire({}, payload);
    KX_CHECK(bytes.size() == 16384);
    KX_CHECK(std::ranges::equal(decode(Channel::data, bytes).value().payload, payload));
    KX_CHECK(wire({}, {}).size() == 40);
    Bytes tiny(39, 0x55);
    KX_CHECK(!encode(Channel::data, {}, {}, tiny));
    KX_CHECK(std::ranges::all_of(tiny, [](auto b){ return b == 0x55; }));
    const auto before = bytes;
    rejects(encode(Channel::data, {}, Bytes(max_payload + 1), bytes), "payload exceeds limit");
    KX_CHECK(bytes == before);
    bytes.resize(header_size + digits.size());
    std::copy(digits.begin(), digits.end(), bytes.begin());
    KX_CHECK(encode(Channel::data, {}, std::span(bytes).first(digits.size()), bytes));
    KX_CHECK(bytes == wire());
}

// Scatter/gather support: encode_header() must produce byte-for-byte the same
// 40-byte header as encode() and must leave the payload region untouched.
KX_TEST(m03_frame_header_only_matches_encode) {
    const Bytes big(max_payload, 0x3c);
    const Bytes empty;
    const Bytes small(digits.begin(), digits.end());
    struct Case { Fields fields; const Bytes* payload; };
    const Case cases[]{
        {{Type::data, 7, 42, 99}, &small}, {{Type::data, 1, 1, 0}, &big},
        {{Type::end_of_stream, 3, 5, 6}, &empty}, {{Type::drain_mark, 2, 11, 0}, &empty}};
    for (const auto& c : cases) {
        const auto full = wire(c.fields, *c.payload);
        Bytes head(header_size + 8, 0xaa);
        auto n = encode_header(Channel::data, c.fields, *c.payload, head);
        KX_CHECK(n && n.value() == header_size);
        KX_CHECK(std::equal(full.begin(), full.begin() + header_size, head.begin()));
        KX_CHECK(std::ranges::all_of(std::span(head).subspan(header_size), [](auto b){ return b == 0xaa; }));
        // Header + borrowed payload, as two gather segments, decodes as one frame.
        Bytes joined(head.begin(), head.begin() + header_size);
        joined.insert(joined.end(), c.payload->begin(), c.payload->end());
        KX_CHECK(joined == full);
        KX_CHECK(decode(Channel::data, joined));
    }
    // Exactly header_size bytes of output is enough; one less is a usage error.
    Bytes exact(header_size), tiny(header_size - 1, 0x55);
    KX_CHECK(encode_header(Channel::data, {}, small, exact));
    auto r = encode_header(Channel::data, {}, small, tiny);
    KX_CHECK(!r && r.error().exit_code() == exit_code::kUsageError);
    KX_CHECK(std::ranges::all_of(tiny, [](auto b){ return b == 0x55; }));
    // Same validation as encode().
    rejects(encode_header(Channel::data, {Type::data, 0, 1, 0}, small, exact), "zero data-channel epoch");
    rejects(encode_header(Channel::data, {Type::data, 1, 0, 0}, small, exact), "zero DATA sequence");
    rejects(encode_header(Channel::data, {}, Bytes(max_payload + 1), exact), "payload exceeds limit");
    rejects(encode_header(Channel::data, {Type::hello, 1, 1, 0}, small, exact), "unknown type for channel");
}

KX_TEST(m03_wire_channel_types) {
    for (auto channel : {Channel::data, Channel::control}) {
        const auto first = channel == Channel::data ? Type::data : Type::hello;
        const auto last = channel == Channel::data ? Type::end_of_stream : Type::error;
        const auto wrong = channel == Channel::data ? Channel::control : Channel::data;
        for (auto n = static_cast<unsigned>(first); n <= static_cast<unsigned>(last); ++n) {
            const auto type = static_cast<Type>(n);
            auto bytes = wire({type, 1, 1, 0}, {}, channel);
            KX_CHECK(decode(channel, bytes).value().fields.type == type);
            rejects(decode(wrong, bytes), "unknown type for channel");
        }
    }
}

KX_TEST(m03_wire_malformed_header) {
    auto check = [](std::size_t offset, std::uint8_t replacement, const char* reason) {
        auto bytes = wire(); bytes[offset] = replacement;
        rejects(decode(Channel::data, bytes), reason);
    };
    check(0, 0, "bad magic"); check(4, 2, "unsupported version");
    check(5, 39, "bad header length"); check(7, 0xff, "unknown type for channel");
    for (std::size_t i = 8; i < 12; ++i) check(i, 1, "reserved bits set");
    check(35, 0x80, "payload exceeds limit"); check(32, 2, "frame size mismatch");
    check(12, 0, "zero data-channel epoch"); check(16, 0, "zero DATA sequence");
    auto bytes = wire();
    for (std::size_t n = 0; n < header_size; ++n)
        rejects(decode(Channel::data, std::span(bytes).first(n)), "truncated header");
    bytes.push_back(0);
    rejects(decode(Channel::data, bytes), "frame size mismatch");
}

KX_TEST(m03_wire_corruption_and_validation_order) {
    auto bytes = wire();
    bytes.back() ^= 1;
    bytes[16] = 0;
    rejects(decode(Channel::data, bytes), "CRC mismatch");
    bytes[9] = 2; bytes[35] = 0xff;
    rejects(decode(Channel::data, bytes), "reserved bits set");
    bytes[4] = 0;
    rejects(decode(Channel::data, bytes), "unsupported version");
}

KX_TEST(m03_data_order_across_epochs) {
    DataOrder order;
    SequenceIds ids;
    Fields fields;
    fields.sequence = ids.next().value();
    KX_CHECK(order.accept(fields, 1));
    rejects(order.accept(fields, 1), "unexpected DATA sequence");
    fields.sequence = 3;
    rejects(order.accept(fields, 1), "unexpected DATA sequence");
    fields.sequence = ids.next().value();
    fields.epoch = 2;
    rejects(order.accept(fields, 1), "wrong epoch");
    KX_CHECK(order.accept(fields, 2));
    fields.epoch = 1;
    rejects(order.accept(fields, 2), "wrong epoch");
    KX_CHECK(order.last() == 2);
    fields = {Type::drain_mark, 2, 1, 0};
    rejects(order.accept(fields, 2), "wrong drain boundary");
    fields.sequence = 2;
    KX_CHECK(order.accept(fields, 2));
    KX_CHECK(order.last() == 2);
}

KX_TEST(m03_parser_every_split) {
    memory::Budget budget;
    memory::BufferPool pool(budget, 1);
    const auto bytes = wire({}, Bytes(max_payload, 0xc7));
    for (std::size_t split = 0; split <= bytes.size(); ++split) {
        DataOrder order;
        FrameParser parser(slot(pool), order);
        auto first = parser.feed(std::span(bytes).first(split), 1);
        KX_CHECK(first && first.value().consumed == split);
        KX_CHECK(first.value().frame.has_value() == (split == bytes.size()));
        if (split < bytes.size()) {
            auto rest = parser.feed(std::span(bytes).subspan(split), 1);
            KX_CHECK(rest && rest.value().frame && rest.value().frame->payload.size() == max_payload);
            KX_CHECK(rest.value().consumed == bytes.size() - split);
        }
        KX_CHECK(order.last() == 1 && parser.finish());
    }
}

KX_TEST(m03_parser_fragmented_and_coalesced) {
    memory::Budget budget;
    memory::BufferPool pool(budget, 1);
    DataOrder order;
    FrameParser parser(slot(pool), order);
    auto bytes = wire();
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        auto step = parser.feed(std::span(bytes).subspan(i, 1), 1);
        KX_CHECK(step && step.value().consumed == 1);
        KX_CHECK(step.value().frame.has_value() == (i + 1 == bytes.size()));
    }
    auto pair = wire({Type::data, 1, 2, 0}, {});
    auto third = wire({Type::data, 1, 3, 0});
    pair.insert(pair.end(), third.begin(), third.end());
    auto step = parser.feed(pair, 1);
    KX_CHECK(step && step.value().frame && step.value().consumed == header_size);
    KX_CHECK(step.value().frame->payload.empty());
    step = parser.feed(std::span(pair).subspan(step.value().consumed), 1);
    KX_CHECK(step && step.value().frame && std::ranges::equal(step.value().frame->payload, digits));
    KX_CHECK(order.last() == 3 && parser.finish());
}

KX_TEST(m03_parser_rejects_truncation) {
    memory::Budget budget;
    memory::BufferPool pool(budget, 1);
    auto bytes = wire();
    for (std::size_t end = 1; end < bytes.size(); ++end) {
        DataOrder order;
        FrameParser parser(slot(pool), order);
        KX_CHECK(parser.feed(std::span(bytes).first(end), 1));
        rejects(parser.finish(), "EOF within frame");
        rejects(parser.feed(bytes, 1), "EOF within frame");
        KX_CHECK(order.last() == 0);
    }
}

KX_TEST(m03_parser_fails_closed) {
    memory::Budget budget;
    memory::BufferPool pool(budget, 1);
    DataOrder order;
    for (unsigned mutation = 0; mutation < 4; ++mutation) {
        FrameParser parser(slot(pool), order);
        auto bytes = wire();
        const char* detail;
        switch (mutation) {
        case 0: bytes[35] = 0x80; bytes.resize(header_size); detail = "payload exceeds limit"; break;
        case 1: bytes.back() ^= 1; detail = "CRC mismatch"; break;
        case 2: bytes[16] = 3; detail = "unexpected DATA sequence"; break;
        default: bytes[12] = 2; detail = "wrong epoch"; break;
        }
        rejects(parser.feed(bytes, 1), detail);
        rejects(parser.feed(wire(), 1), detail);
        KX_CHECK(order.last() == 0);
    }
    FrameParser control(slot(pool));
    auto bytes = wire({Type::hello, 0, 0, 0}, {}, Channel::control);
    KX_CHECK(control.feed(bytes, 0).value().frame.has_value());
    KX_CHECK(control.finish());
    KX_CHECK(!control.feed(bytes, 0));
}
