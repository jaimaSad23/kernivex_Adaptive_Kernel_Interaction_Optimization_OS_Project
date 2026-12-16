#pragma once
#include "kernivex/process/session.hpp"
#include <array>
#include <memory>
#include <span>
#include <cstdint>
#include <cstddef>

namespace kernivex::transport {
// One owner/thread per endpoint; one ordered producer -> consumer stream.
// No operation remains in flight when a public function returns. An error in
// transfer is terminal for that endpoint (the session must abort or roll back).
enum class Kind : std::uint8_t { pipe = 1, socket = 2, shm = 3 };
enum class Notify : std::uint8_t { per_message=1, per_batch, sleep_flag, grouped };
const char* name(Notify mode) noexcept;
inline constexpr std::size_t max_batch = 128;
inline constexpr std::uint32_t default_slots = 64;
inline constexpr std::uint32_t max_slots = 1024;
using process::Deadline;
struct Offer {
    Kind kind = Kind::pipe;
    std::uint16_t port = 0; // TCP only, host byte order
    std::uint32_t slots = 0; // SHM only, power of two
    bool operator==(const Offer&) const = default;
};
using OfferBytes = std::array<std::uint8_t, 12>;
core::Result<OfferBytes> encode_offer(Offer offer);
core::Result<Offer> decode_offer(std::span<const std::uint8_t> bytes);
const char* name(Kind kind) noexcept;
struct Stats {
    std::uint64_t submissions = 0; // actual data-moving API issues / ring publications
    std::uint64_t completions = 0; // successfully retired issues / ring publications or reads
    std::uint64_t notifications = 0; // SetEvent calls (including failure)
    std::uint64_t wakeups = 0; // successful event waits followed by observed work
    std::uint64_t late_wakeups = 0; // timed-out waits followed by observed work
    // Actual calls in selected data-path wrapper families, not NT syscalls.
    // Snapshot after AUTH/accept to exclude setup; includes EOS/finish.
    std::uint64_t read_calls=0, write_calls=0, wait_calls=0, reset_calls=0;
    std::uint64_t completion_queries=0, cancel_calls=0, peer_checks=0;
    std::uint64_t socket_error_queries=0, shutdown_calls=0;
    [[nodiscard]] std::uint64_t api_calls() const noexcept {
        return read_calls+write_calls+wait_calls+reset_calls+completion_queries+cancel_calls+
            peer_checks+socket_error_queries+shutdown_calls+notifications;
    }
    bool operator==(const Stats&) const = default;
};
class ITransport {
public:
    virtual ~ITransport() = default;
    [[nodiscard]] virtual Offer offer() const noexcept = 0;
    [[nodiscard]] virtual Stats stats() const noexcept = 0;
    // Single owner, between batches only. SHM sender data notifications;
    // space notifications keep the sleep-flag protocol.
    virtual core::Result<void> set_notification(Notify mode) = 0;
    virtual core::Result<void> enable_iocp() = 0;
    // Server opens before offering endpoint; TCP validates AUTH before accepting DATA.
    virtual core::Result<void> accept(DWORD expected_pid, HANDLE peer,
        const process::SessionToken& token, Deadline deadline) = 0;
    // Encode an entire batch before any submission. Borrowed payloads only need
    // to survive this call. One contiguous stream buffer, at most 128 frames.
    virtual core::Result<void> send_batch(std::span<const protocol::FrameView> frames, Deadline deadline) = 0;
    // Returned frame borrows endpoint storage until next receive or close.
    virtual core::Result<protocol::FrameView> receive(Deadline deadline) = 0;
    // Called only after sending EOS. TCP half-closes; pipe remains open until
    // consumer feedback; SHM announces closed after publication of final slot.
    virtual core::Result<void> shutdown_send(Deadline deadline) = 0;
    virtual void close() noexcept = 0;
};
core::Result<std::unique_ptr<ITransport>> listen(Kind kind, const process::SessionId& id,
    std::uint32_t epoch, const memory::Budget& budget, std::uint32_t slots = default_slots);
core::Result<std::unique_ptr<ITransport>> connect(Offer offer, const process::Identity& identity,
    std::uint32_t epoch, const memory::Budget& budget, Deadline deadline);
}
