#pragma once
#include "kernivex/transport/transport.hpp"
#include "kernivex/runtime/measurement.hpp"

namespace kernivex::runtime {
// FNV-1a over little-endian (sequence u64, payload CRC u32) pairs.
// Not cryptographic. CRC protects each payload, and DataOrder enforces continuity.
struct Digest {
    std::uint64_t count = 0;
    std::uint64_t checksum = 14695981039346656037ull;
    void add(std::uint64_t sequence, std::span<const std::uint8_t> payload) noexcept;
    bool operator==(const Digest&) const = default;
};
using Feedback = std::array<std::uint8_t, 16>;
Feedback encode_feedback(Digest digest) noexcept;
core::Result<Digest> decode_feedback(std::span<const std::uint8_t> bytes);
// Initial epoch only. Future migration will reuse the transport factories but
// coordinate its own prepare/drain/commit protocol.
core::Result<std::unique_ptr<transport::ITransport>> begin_data(process::ProducerSession& session,
    transport::Kind kind, const memory::Budget& budget, process::Deadline deadline,
    std::uint32_t slots = transport::default_slots, const MeasurementConfig* measured = nullptr);
core::Result<Digest> finish_data(process::ProducerSession& session, transport::ITransport& data,
    Digest expected, process::Deadline deadline);
core::Result<MeasurementReport> finish_measured(process::ProducerSession& session,transport::ITransport& data,
    Digest expected,std::uint64_t payload_bytes,process::Deadline deadline);
// Production child: first post-HELLO frame is DATA_OFFER or control-only SHUTDOWN.
core::Result<void> consume_session(process::ConsumerSession& session, const memory::Budget& budget,
    process::Deadline deadline);
}
