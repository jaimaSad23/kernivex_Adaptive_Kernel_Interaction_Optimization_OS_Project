#pragma once
#include "kernivex/transport/transport.hpp"
namespace kernivex::transport::detail {
using core::Error;
inline Error invalid(const char* msg) { return Error::kernivex("data protocol", msg, exit_code::kIntegrityFailure); }
inline Error timeout(const char* op) { return Error::kernivex(op, "deadline exceeded", exit_code::kTimeout); }
inline Error failure(const char* op, const char* msg) { return Error::kernivex(op, msg, exit_code::kRuntimeError); }
inline bool stream_eof(const Error& e) {
    return (e.domain() == core::ErrorDomain::Win32 &&
        (e.code() == ERROR_BROKEN_PIPE || e.code() == ERROR_PIPE_NOT_CONNECTED || e.code() == ERROR_NO_DATA)) ||
        (e.domain() == core::ErrorDomain::Kernivex && e.operation() == "TCP EOF");
}
inline bool expired(Deadline d) { return process::remaining_ms(d) == 0; }
inline bool peer_exited(HANDLE peer, Stats* stats=nullptr) {
    if (!peer) return false;
    if (stats) ++stats->peer_checks;
    return ::WaitForSingleObject(peer, 0) == WAIT_OBJECT_0;
}
class Wire {
public:
    virtual ~Wire() = default;
    virtual Offer offer() const noexcept = 0;
    virtual core::Result<void> accept(DWORD, HANDLE, const process::SessionToken&, Deadline) = 0;
    virtual core::Result<void> write(std::span<const std::uint8_t>, Deadline) = 0;
    virtual core::Result<std::size_t> read(std::span<std::uint8_t>, Deadline) = 0;
    virtual core::Result<void> finish(Deadline) = 0;
    virtual void close() noexcept = 0;
    // Scatter/gather send: the segments are written in order as one byte stream,
    // exactly like write() of their concatenation, without first copying them
    // into one buffer. Only transports that report support implement it.
    static constexpr std::size_t max_gather_segments = 2 * max_batch;
    [[nodiscard]] virtual bool supports_gather() const noexcept { return false; }
    virtual core::Result<void> write_gather(std::span<const std::span<const std::uint8_t>>, Deadline) {
        return failure("gather write","unsupported transport");
    }
    virtual core::Result<void> set_notification(Notify) { return failure("notification","not a shared-memory sender"); }
    virtual core::Result<void> enable_iocp() { return failure("IOCP","unsupported transport"); }
    Stats counters{};
};
// Byte-stream read and write are exact or terminal; never retry a partial
// frame as if nothing was sent. All frame fields checked before payload read.
class Stream : public Wire {
public:
    core::Result<void> write(std::span<const std::uint8_t> bytes, Deadline d) override {
        return transfer({}, bytes, d);
    }
    core::Result<std::size_t> read(std::span<std::uint8_t> bytes, Deadline d) override {
        auto step = transfer(bytes.first(protocol::header_size), {}, d);
        if (!step) return step.error();
        auto header = protocol::decode_header(protocol::Channel::data, bytes.first(protocol::header_size));
        if (!header) return header.error();
        const auto len = header.value().length;
        if (len) {
            step = transfer(bytes.subspan(protocol::header_size, len), {}, d);
            if (!step) {
                if (stream_eof(step.error())) return invalid("truncated frame payload");
                return step.error();
            }
        }
        return protocol::header_size + len;
    }
protected:
    // Exactly one span nonempty. Each concrete transport loops over partial I/O.
    virtual core::Result<void> transfer(std::span<std::uint8_t> input,
        std::span<const std::uint8_t> output, Deadline) = 0;
};
core::Result<std::unique_ptr<Wire>> pipe_listen(const process::SessionId&, std::uint32_t);
core::Result<std::unique_ptr<Wire>> pipe_connect(const process::SessionId&, std::uint32_t, Deadline);
core::Result<std::unique_ptr<Wire>> socket_listen(std::uint32_t);
core::Result<std::unique_ptr<Wire>> socket_connect(Offer, const process::Identity&, std::uint32_t, Deadline);
core::Result<std::unique_ptr<Wire>> shm_listen(const process::SessionId&, std::uint32_t, std::uint32_t, const memory::Budget&);
core::Result<std::unique_ptr<Wire>> shm_connect(const process::SessionId&, std::uint32_t, std::uint32_t, const memory::Budget&, Deadline);
}
