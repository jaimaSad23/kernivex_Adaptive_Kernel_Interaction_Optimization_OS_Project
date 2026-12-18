#include "wire.hpp"
#include <algorithm>
#include <array>
#include <new>

namespace kernivex::transport {
namespace {
using namespace detail;
bool valid(Offer o) {
    switch (o.kind) {
    case Kind::pipe: return o.port == 0 && o.slots == 0;
    case Kind::socket: return o.port != 0 && o.slots == 0;
    case Kind::shm: return o.port == 0 && o.slots >= 2 && o.slots <= max_slots && (o.slots & (o.slots - 1)) == 0;
    }
    return false;
}
class Endpoint final : public ITransport {
public:
    Endpoint(std::unique_ptr<Wire> wire, bool sender, std::uint32_t epoch, const memory::Budget& budget)
        : wire_(std::move(wire)), pool_(budget, 1, (sender ? max_batch : 1) * protocol::max_frame),
          sender_(sender), ready_(!sender), epoch_(epoch) {
        if (pool_.acquire(lease_) != memory::Flow::ok) throw std::bad_alloc();
    }
    ~Endpoint() override { close(); }
    Offer offer() const noexcept override { return wire_->offer(); }
    Stats stats() const noexcept override { return wire_->counters; }
    core::Result<void> set_notification(Notify mode) override {
        if (!sender_ || !ready_ || closed_ || eos_) return failure("notification","invalid endpoint state");
        return wire_->set_notification(mode);
    }
    core::Result<void> enable_iocp() override {
        if(!ready_||closed_||eos_) return failure("IOCP","invalid endpoint state");
        return wire_->enable_iocp();
    }
    core::Result<void> accept(DWORD pid, HANDLE peer, const process::SessionToken& token, Deadline d) override {
        if (!sender_ || ready_ || closed_) return failure("data accept", "invalid endpoint state");
        auto result = wire_->accept(pid, peer, token, d);
        if (!result) { close(); return result.error(); }
        ready_ = true;
        return {};
    }
    core::Result<void> send_batch(std::span<const protocol::FrameView> frames, Deadline d) override {
        if (!sender_ || !ready_ || closed_ || eos_) return failure("send batch", "endpoint not writable");
        if (frames.empty() || frames.size() > max_batch) return invalid("batch count out of range");
        bool eos = false;
        core::Result<void> result;
        if (wire_->supports_gather()) {
            // Scatter/gather: only the 40-byte headers are written into the lease;
            // each payload stays in the caller's buffer (borrowed for this call)
            // and is sent from there as a second segment of the same WSASend.
            std::array<std::span<const std::uint8_t>, 2 * max_batch> segments;
            std::size_t offset = 0, count = 0;
            for (const auto& frame : frames) {
                if (frame.fields.epoch != epoch_ || frame.fields.type == protocol::Type::auth || eos)
                    return invalid("invalid outbound data frame or frame after EOS");
                auto size = protocol::encode_header(protocol::Channel::data, frame.fields, frame.payload,
                    lease_.storage().subspan(offset));
                if (!size) return size.error();
                segments[count++] = lease_.storage().subspan(offset, size.value());
                offset += size.value();
                if (!frame.payload.empty()) segments[count++] = frame.payload;
                eos = frame.fields.type == protocol::Type::end_of_stream;
            }
            result = wire_->write_gather(std::span<const std::span<const std::uint8_t>>(segments).first(count), d);
        } else {
            std::size_t offset = 0;
            for (const auto& frame : frames) {
                if (frame.fields.epoch != epoch_ || frame.fields.type == protocol::Type::auth || eos)
                    return invalid("invalid outbound data frame or frame after EOS");
                auto size = protocol::encode(protocol::Channel::data, frame.fields, frame.payload, lease_.storage().subspan(offset));
                if (!size) return size.error();
                offset += size.value();
                eos = frame.fields.type == protocol::Type::end_of_stream;
            }
            result = wire_->write(lease_.storage().first(offset), d);
        }
        if (!result) { close(); return result.error(); }
        eos_ = eos;
        return {};
    }
    core::Result<protocol::FrameView> receive(Deadline d) override {
        if (sender_ || !ready_ || closed_ || eos_) return failure("receive data", "endpoint not readable");
        auto size = wire_->read(lease_.storage(), d);
        if (!size) { close(); return size.error(); }
        auto frame = protocol::decode(protocol::Channel::data, lease_.storage().first(size.value()));
        if (!frame) { close(); return frame.error(); }
        if (frame.value().fields.epoch != epoch_ || frame.value().fields.type == protocol::Type::auth) {
            close(); return invalid("unexpected epoch or AUTH after endpoint setup");
        }
        eos_ = frame.value().fields.type == protocol::Type::end_of_stream;
        return frame;
    }
    core::Result<void> shutdown_send(Deadline d) override {
        if (!sender_ || closed_ || !eos_) return failure("data shutdown", "EOS not sent");
        if (finished_) return {};
        auto result = wire_->finish(d);
        if (!result) { close(); return result.error(); }
        finished_ = true;
        return {};
    }
    void close() noexcept override {
        if (!closed_) {
            wire_->close();
            lease_.reset();
            pool_.close();
            closed_ = true;
        }
    }
private:
    std::unique_ptr<Wire> wire_;
    memory::BufferPool pool_;
    memory::BufferLease lease_;
    bool sender_, ready_, closed_ = false, eos_ = false, finished_ = false;
    std::uint32_t epoch_;
};
core::Result<std::unique_ptr<ITransport>> wrap(core::Result<std::unique_ptr<Wire>> wire,
    bool sender, std::uint32_t epoch, const memory::Budget& budget) {
    if (!wire) return wire.error();
    try { return std::unique_ptr<ITransport>(new Endpoint(std::move(wire).value(), sender, epoch, budget)); }
    catch (const std::bad_alloc&) { return failure("data endpoint", "insufficient buffer budget"); }
}
}
const char* name(Kind kind) noexcept {
    switch (kind) { case Kind::pipe: return "pipe"; case Kind::socket: return "socket"; case Kind::shm: return "shm"; }
    return "unknown";
}
const char* name(Notify mode) noexcept {
    switch(mode) {
    case Notify::per_message:return "per-message"; case Notify::per_batch:return "per-batch";
    case Notify::sleep_flag:return "sleep-flag"; case Notify::grouped:return "grouped";
    } return "unknown";
}
core::Result<OfferBytes> encode_offer(Offer o) {
    if (!valid(o)) return detail::invalid("invalid endpoint offer");
    OfferBytes b{};
    b[0] = 1; b[1] = static_cast<std::uint8_t>(o.kind);
    b[4] = static_cast<std::uint8_t>(o.port); b[5] = static_cast<std::uint8_t>(o.port >> 8);
    for (unsigned i = 0; i < 4; ++i) b[8+i] = static_cast<std::uint8_t>(o.slots >> (i*8));
    return b;
}
core::Result<Offer> decode_offer(std::span<const std::uint8_t> b) {
    if (b.size() != OfferBytes{}.size() || b[0] != 1 || b[2] || b[3] || b[6] || b[7])
        return detail::invalid("malformed endpoint offer");
    Offer o{static_cast<Kind>(b[1]), static_cast<std::uint16_t>(b[4] | (unsigned(b[5]) << 8)), 0};
    for (unsigned i = 0; i < 4; ++i) o.slots |= std::uint32_t(b[8+i]) << (i*8);
    if (!valid(o)) return detail::invalid("invalid endpoint fields");
    return o;
}
core::Result<std::unique_ptr<ITransport>> listen(Kind kind, const process::SessionId& id,
    std::uint32_t epoch, const memory::Budget& budget, std::uint32_t slots) {
    if (!epoch) return detail::invalid("zero epoch");
    using namespace detail;
    switch (kind) {
    case Kind::pipe: return wrap(pipe_listen(id, epoch), true, epoch, budget);
    case Kind::socket: return wrap(socket_listen(epoch), true, epoch, budget);
    case Kind::shm:
        if (!valid({kind, 0, slots})) return invalid("invalid ring size");
        return wrap(shm_listen(id, epoch, slots, budget), true, epoch, budget);
    }
    return invalid("unknown transport");
}
core::Result<std::unique_ptr<ITransport>> connect(Offer offer, const process::Identity& identity,
    std::uint32_t epoch, const memory::Budget& budget, Deadline d) {
    if (!epoch || !valid(offer)) return detail::invalid("invalid endpoint");
    using namespace detail;
    switch (offer.kind) {
    case Kind::pipe: return wrap(pipe_connect(identity.id, epoch, d), false, epoch, budget);
    case Kind::socket: return wrap(socket_connect(offer, identity, epoch, d), false, epoch, budget);
    case Kind::shm: return wrap(shm_connect(identity.id, epoch, offer.slots, budget, d), false, epoch, budget);
    }
    return invalid("unknown transport");
}
}
