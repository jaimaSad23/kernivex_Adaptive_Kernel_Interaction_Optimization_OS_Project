#include "wire.hpp"
#include <algorithm>
#include <cstring>
#include <limits>
#include <optional>

namespace kernivex::transport::detail {
namespace {
constexpr std::size_t slots_offset = 4096;
constexpr std::size_t tail_offset = 64, head_offset = 128;
constexpr std::size_t consumer_sleeping = 192, producer_sleeping = 256, closed_offset = 320;
constexpr std::uint32_t layout_version = 1;
static_assert(sizeof(LONG) == 4 && sizeof(LONG64) == 8);
std::wstring base_name(const process::SessionId& id, std::uint32_t epoch) {
    return L"Local\\kernivex-" + process::id_hex(id) + L"-shm-" + std::to_wstring(epoch);
}
std::size_t mapping_size(std::uint32_t slots) { return slots_offset + std::size_t(slots)*protocol::max_frame; }
void put32(std::uint8_t* p, std::uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(v >> (8*i));
}
std::uint32_t get32(const std::uint8_t* p) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= std::uint32_t(p[i]) << (8*i);
    return value;
}
class Shm final : public Wire {
public:
    Shm(bool sender, std::uint32_t slots, memory::Budget::Reservation reservation)
        : charge_(std::move(reservation)), sender_(sender), slots_(slots) {}
    ~Shm() override { close(); }
    Offer offer() const noexcept override { return {Kind::shm, 0, slots_}; }
    core::Result<void> accept(DWORD pid, HANDLE peer, const process::SessionToken&, Deadline d) override {
        if (!pid || !active_) return failure("SHM accept", "invalid endpoint state");
        peer_ = peer;
        if (peer_exited(peer_, &counters)) return failure("SHM accept", "child exited");
        if (expired(d)) return timeout("SHM accept");
        // Peer readiness is confirmed over the independent authenticated
        // control channel. The producer must not publish before DATA_READY.
        return {};
    }
    void initialize(const process::SessionId& id) {
        std::memset(view.bytes(), 0, slots_offset);
        std::memcpy(view.bytes(), "KXSH", 4);
        put32(view.bytes()+4, layout_version); // u16 version, u16 reserved = 0
        std::copy(id.begin(), id.end(), view.bytes()+8);
        put32(view.bytes()+24, slots_);
        put32(view.bytes()+28, static_cast<std::uint32_t>(protocol::max_frame));
        // Publication of the initialized layout is ordered before the offer.
        ::InterlockedExchange64(counter(tail_offset), 0);
        active_ = true;
    }
    core::Result<void> validate(const process::SessionId& id) {
        (void)load64(tail_offset); // acquire full barrier before immutable fields
        auto* b = view.bytes();
        if (std::memcmp(b, "KXSH", 4) != 0 || get32(b+4) != layout_version ||
            !std::equal(id.begin(), id.end(), b+8) || get32(b+24) != slots_ ||
            get32(b+28) != protocol::max_frame ||
            !std::all_of(b+32, b+64, [](std::uint8_t v){return v==0;}))
            return invalid("shared-memory layout or session mismatch");
        if (load64(head_offset) != 0 || load64(tail_offset) != 0 || load32(closed_offset) != 0)
            return invalid("shared-memory ring not initially empty and open");
        active_ = true;
        return {};
    }
    core::Result<void> set_notification(Notify mode) override {
        if (!sender_ || !active_ || mode<Notify::per_message || mode>Notify::grouped)
            return failure("SHM notification", "invalid mode or endpoint");
        notify_mode_=mode;
        return {};
    }
    core::Result<void> write(std::span<const std::uint8_t> bytes, Deadline d) override {
        if (!sender_ || !active_) return failure("SHM write", "invalid endpoint state");
        std::size_t pending=0;
        // In grouped modes flush a notification before waiting for ring space.
        // Otherwise a batch larger than the ring could deadlock with a sleeping reader.
        auto flush=[&]() -> core::Result<void> {
            if (!pending) return {};
            pending=0;
            if (notify_mode_==Notify::per_message || notify_mode_==Notify::per_batch)
                return signal(data_event.get());
            return notify(consumer_sleeping,data_event.get());
        };
        while (!bytes.empty()) {
            auto h = protocol::decode_header(protocol::Channel::data, bytes);
            if (!h) return h.error();
            const auto n = protocol::header_size + h.value().length;
            if (n > bytes.size()) return invalid("truncated batch in SHM write");
            if (pending) {
                auto available=inspect(true);
                if(!available) return available.error();
                if(!available.value()) { auto r=flush(); if(!r) return r.error(); }
            }
            auto ready = wait_ready(true, d);
            if (!ready) return ready.error();
            const LONG64 tail = ready.value();
            if (tail == (std::numeric_limits<LONG64>::max)()) return invalid("ring counter exhausted");
            std::memcpy(slot(tail), bytes.data(), n);
            // Full barrier: all bytes are visible before advancing tail.
            ::InterlockedExchange64(counter(tail_offset), tail+1);
            ++counters.submissions; ++counters.completions;
            ++pending;
            if (notify_mode_==Notify::per_message || notify_mode_==Notify::sleep_flag ||
                (notify_mode_==Notify::grouped && pending>=8)) {
                auto r=flush(); if(!r) return r.error();
            }
            bytes = bytes.subspan(n);
        }
        return flush();
    }
    core::Result<std::size_t> read(std::span<std::uint8_t> bytes, Deadline d) override {
        if (sender_ || !active_) return failure("SHM read", "invalid endpoint state");
        auto ready = wait_ready(false, d);
        if (!ready) return ready.error();
        const LONG64 head = ready.value();
        auto* source = slot(head);
        std::memcpy(bytes.data(), source, protocol::header_size);
        auto h = protocol::decode_header(protocol::Channel::data, bytes.first(protocol::header_size));
        if (!h) return h.error();
        const auto n = protocol::header_size + h.value().length;
        if (n > bytes.size()) return invalid("invalid shared-memory slot length");
        if (h.value().length) std::memcpy(bytes.data()+protocol::header_size, source+protocol::header_size, h.value().length);
        // Copy to private budgeted storage before making this slot reusable.
        ::InterlockedExchange64(counter(head_offset), head+1);
        ++counters.submissions; ++counters.completions;
        auto signal = notify(producer_sleeping, space_event.get());
        if (!signal) return signal.error();
        return n;
    }
    core::Result<void> finish(Deadline d) override {
        if (expired(d)) return timeout("SHM finish");
        ::InterlockedExchange(flag(closed_offset), 1);
        ++counters.notifications;
        if (!::SetEvent(data_event.get())) return Error::last_win32("SetEvent(SHM finish)");
        return {};
    }
    void close() noexcept override {
        if (active_) {
            // Either peer may close. Receiver may drain published frames after
            // closed is set, but the sender cannot publish a new batch.
            ::InterlockedExchange(flag(closed_offset), 1);
            if (data_event) { ++counters.notifications; (void)::SetEvent(data_event.get()); }
            if (space_event) { ++counters.notifications; (void)::SetEvent(space_event.get()); }
        }
        active_ = false;
        view.reset(); mapping.reset(); data_event.reset(); space_event.reset();
        charge_.reset(); peer_ = nullptr;
    }
    core::UniqueHandle mapping, data_event, space_event;
    core::MappedView view;
private:
    volatile LONG64* counter(std::size_t offset) const {
        return reinterpret_cast<volatile LONG64*>(view.bytes()+offset);
    }
    volatile LONG* flag(std::size_t offset) const {
        return reinterpret_cast<volatile LONG*>(view.bytes()+offset);
    }
    LONG64 load64(std::size_t offset) const { return ::InterlockedCompareExchange64(counter(offset), 0, 0); }
    LONG load32(std::size_t offset) const { return ::InterlockedCompareExchange(flag(offset), 0, 0); }
    std::uint8_t* slot(LONG64 index) const {
        return view.bytes()+slots_offset+(static_cast<std::uint64_t>(index)&(slots_-1))*protocol::max_frame;
    }
    core::Result<void> signal(HANDLE event) {
        ++counters.notifications;
        if (!::SetEvent(event)) return Error::last_win32("SetEvent(SHM)");
        return {};
    }
    core::Result<void> notify(std::size_t offset, HANDLE event) {
        if (load32(offset)) return signal(event);
        return {};
    }
    // Return own counter when work/space available; nullopt when empty/full.
    core::Result<std::optional<LONG64>> inspect(bool writing) const {
        // Each side owns one index; only the peer-owned index can change.
        const auto tail = load64(tail_offset), head = load64(head_offset);
        if (head < 0 || tail < head || static_cast<std::uint64_t>(tail-head) > slots_)
            return invalid("shared-memory head/tail invariant violated");
        const bool closed = load32(closed_offset) != 0;
        if (writing && closed) return failure("SHM write", "peer closed");
        const bool ready = writing ? static_cast<std::uint64_t>(tail-head) < slots_ : tail != head;
        if (ready) return std::optional<LONG64>{writing ? tail : head};
        if (closed) return failure("SHM read", "peer closed before EOS");
        return std::optional<LONG64>{};
    }
    core::Result<LONG64> wait_ready(bool writing, Deadline d) {
        const auto sleeping = writing ? producer_sleeping : consumer_sleeping;
        const auto event = writing ? space_event.get() : data_event.get();
        while (!expired(d)) {
            if (peer_exited(peer_, &counters)) return failure("SHM wait", "child exited");
            auto result = inspect(writing);
            if (!result) return result.error();
            if (result.value()) return *result.value();
            ::InterlockedExchange(flag(sleeping), 1);
            // Mandatory recheck after publication of sleeping flag. Clear the
            // flag on every path, including exceptions during error creation.
            struct Clear { volatile LONG* p; ~Clear(){ ::InterlockedExchange(p, 0); } } clear{flag(sleeping)};
            result = inspect(writing);
            if (!result) return result.error();
            if (result.value()) return *result.value();
            HANDLE handles[]{event, peer_};
            ++counters.wait_calls;
            const auto wait = ::WaitForMultipleObjects(peer_ ? 2u : 1u, handles, FALSE, process::remaining_ms(d));
            const auto error = wait == WAIT_FAILED ? ::GetLastError() : ERROR_SUCCESS;
            if (wait == WAIT_FAILED) return Error::win32("WaitForMultipleObjects(SHM)", error);
            if (peer_ && wait == WAIT_OBJECT_0+1) return failure("SHM wait", "child exited");
            if (wait != WAIT_OBJECT_0 && wait != WAIT_TIMEOUT) return failure("SHM wait", "unexpected wait result");
            result = inspect(writing);
            if (!result) return result.error();
            if (wait == WAIT_TIMEOUT) {
                if (result.value()) ++counters.late_wakeups; // includes publication racing the deadline
                return timeout("SHM wait");
            }
            if (result.value()) { ++counters.wakeups; return *result.value(); }
        }
        return timeout("SHM wait");
    }
    std::optional<memory::Budget::Reservation> charge_;
    bool sender_, active_ = false;
    std::uint32_t slots_;
    Notify notify_mode_=Notify::sleep_flag;
    HANDLE peer_ = nullptr;
};
core::Result<core::UniqueHandle> new_event(const std::wstring& name, SECURITY_ATTRIBUTES& sa) {
    ::SetLastError(ERROR_SUCCESS);
    HANDLE raw = ::CreateEventW(&sa, FALSE, FALSE, name.c_str());
    const auto e = ::GetLastError();
    core::UniqueHandle handle(raw);
    if (!handle) return Error::win32("CreateEventW(SHM)", e);
    if (e == ERROR_ALREADY_EXISTS) return invalid("SHM event name collision");
    return handle;
}
}
core::Result<std::unique_ptr<Wire>> shm_listen(const process::SessionId& id, std::uint32_t epoch,
    std::uint32_t slots, const memory::Budget& budget) {
    const auto size = mapping_size(slots);
    auto charge = budget.reserve(size);
    if (!charge) return failure("SHM mapping", "insufficient application buffer budget");
    auto ring = std::make_unique<Shm>(true, slots, std::move(*charge));
    auto security = process::CurrentUserSecurity::create();
    if (!security) return security.error();
    auto sa = security.value().attributes();
    const auto name = base_name(id, epoch);
    ::SetLastError(ERROR_SUCCESS);
    HANDLE raw = ::CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, static_cast<DWORD>(size), name.c_str());
    const auto error = ::GetLastError();
    ring->mapping.reset(raw);
    if (!ring->mapping) return Error::win32("CreateFileMappingW(data)", error);
    if (error == ERROR_ALREADY_EXISTS) return invalid("SHM mapping name collision");
    ring->view.reset(::MapViewOfFile(ring->mapping.get(), FILE_MAP_ALL_ACCESS, 0, 0, size), size);
    if (!ring->view) return Error::last_win32("MapViewOfFile(data)");
    auto event = new_event(name+L"-data", sa);
    if (!event) return event.error();
    ring->data_event = std::move(event).value();
    event = new_event(name+L"-space", sa);
    if (!event) return event.error();
    ring->space_event = std::move(event).value();
    ring->initialize(id);
    return std::unique_ptr<Wire>(std::move(ring));
}
core::Result<std::unique_ptr<Wire>> shm_connect(const process::SessionId& id, std::uint32_t epoch,
    std::uint32_t slots, const memory::Budget& budget, Deadline d) {
    if (expired(d)) return timeout("SHM connect");
    const auto size = mapping_size(slots);
    auto charge = budget.reserve(size);
    if (!charge) return failure("SHM mapping", "insufficient application buffer budget");
    auto ring = std::make_unique<Shm>(false, slots, std::move(*charge));
    const auto name = base_name(id, epoch);
    ring->mapping.reset(::OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name.c_str()));
    if (!ring->mapping) return Error::last_win32("OpenFileMappingW(data)");
    ring->view.reset(::MapViewOfFile(ring->mapping.get(), FILE_MAP_ALL_ACCESS, 0, 0, size), size);
    if (!ring->view) return Error::last_win32("MapViewOfFile(data)");
    ring->data_event.reset(::OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, (name+L"-data").c_str()));
    if (!ring->data_event) return Error::last_win32("OpenEventW(SHM data)");
    ring->space_event.reset(::OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, (name+L"-space").c_str()));
    if (!ring->space_event) return Error::last_win32("OpenEventW(SHM space)");
    auto result = ring->validate(id);
    if (!result) return result.error();
    return std::unique_ptr<Wire>(std::move(ring));
}
}
