#pragma once
#include "kernivex/process/child_process.hpp"
#include "kernivex/protocol/frame.hpp"
#include <memory>

namespace kernivex::process {
// Independent byte-mode, local control pipe. Single owner/thread; no concurrent
// send/receive/close. Future runtime routes all control through its control thread.
// FrameView from receive borrows one budgeted slot until the next send/receive/close.
// This pipe is never associated with an IOCP. Each event-overlapped operation is
// fully retired before return, including cancellation. Any stream error closes it.
class ControlChannel {
public:
    ControlChannel(const ControlChannel&) = delete;
    ControlChannel& operator=(const ControlChannel&) = delete;
    static core::Result<std::unique_ptr<ControlChannel>> listen(
        const SessionId& id, const memory::Budget& budget);
    static core::Result<std::unique_ptr<ControlChannel>> connect(
        const SessionId& id, const memory::Budget& budget, Deadline deadline);
    // Parent-only. Authenticate PID before sending any frame or secret.
    core::Result<void> accept(DWORD expected_pid, HANDLE child, Deadline deadline);
    core::Result<void> send(protocol::Type type, std::uint32_t epoch,
        std::span<const std::uint8_t> payload, Deadline deadline);
    core::Result<protocol::FrameView> receive(Deadline deadline);
    void close() noexcept;
    [[nodiscard]] bool connected() const noexcept { return connected_; }
private:
    ControlChannel(core::UniqueHandle handle, const memory::Budget& budget, bool connected);
    static core::Result<std::unique_ptr<ControlChannel>> make(
        core::UniqueHandle handle, const memory::Budget& budget, bool connected);
    core::Result<void> transfer(std::span<std::uint8_t> bytes, bool write, Deadline deadline);
    core::UniqueHandle pipe_;
    memory::BufferPool pool_;
    memory::BufferLease lease_;
    std::uint64_t sent_ = 0, received_ = 0;
    bool connected_ = false;
};
}
