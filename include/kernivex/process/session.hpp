#pragma once
#include "kernivex/process/control_channel.hpp"

namespace kernivex::process {
inline constexpr std::uint32_t initial_epoch = 1;
inline constexpr auto startup_timeout = std::chrono::seconds(5);
inline constexpr auto shutdown_timeout = std::chrono::seconds(5);
enum class State { init, spawned, handshake, ready, running, draining, aborting, closed };
class Lifecycle {
public:
    [[nodiscard]] State state() const noexcept { return state_; }
    core::Result<void> advance(State next);
private:
    State state_ = State::init;
};
// M04 control payload contract: HELLO and HELLO_ACK contain 16-byte session id
// followed by the 16-byte secret. SHUTDOWN/ACK contain only the 16-byte id.
// Header version is the existing M03 v1; epoch is 1; sequences are per direction.
using HelloPayload = std::array<std::uint8_t, 32>;
HelloPayload hello_payload(const Identity& identity) noexcept;
core::Result<Identity> decode_hello(const protocol::FrameView& frame, const SessionId& expected);
core::Result<void> validate_hello_ack(const protocol::FrameView& frame, const Identity& expected);
core::Result<void> validate_shutdown(const protocol::FrameView& frame, protocol::Type expected_type,
                                      const SessionId& expected, std::uint32_t epoch = initial_epoch);

class ProducerSession {
public:
    ~ProducerSession();
    ProducerSession(const ProducerSession&) = delete;
    ProducerSession& operator=(const ProducerSession&) = delete;
    static core::Result<std::unique_ptr<ProducerSession>> start(
        const std::filesystem::path& consumer_exe, const memory::Budget& budget, Deadline deadline);
    [[nodiscard]] State state() const noexcept { return lifecycle_.state(); }
    [[nodiscard]] std::uint32_t epoch() const noexcept { return epoch_; }
    // Migration engine only, after a validated COMMIT/ACK.
    void commit_epoch(std::uint32_t epoch) noexcept { epoch_=epoch; }
    [[nodiscard]] const Identity& identity() const noexcept { return identity_; }
    [[nodiscard]] DWORD child_pid() const noexcept { return child_ ? child_->pid() : 0; }
    [[nodiscard]] HANDLE child_handle() const noexcept { return child_ ? child_->handle() : nullptr; }
    // Borrowed, single-threaded. Future M05+ runtime uses it for endpoint setup.
    [[nodiscard]] ControlChannel* control() noexcept { return control_.get(); }
    core::Result<void> mark_running(); // only after data channel up (future milestones)
    core::Result<void> shutdown(Deadline deadline);
    // Emergency path; close pipe, terminate ONLY the owned child and report failures.
    core::Result<void> abort();
private:
    ProducerSession() = default;
    Identity identity_{};
    Lifecycle lifecycle_;
    std::uint32_t epoch_=initial_epoch;
    std::unique_ptr<ChildProcess> child_;
    std::unique_ptr<ControlChannel> control_;
};

class ConsumerSession {
public:
    ~ConsumerSession();
    ConsumerSession(const ConsumerSession&) = delete;
    ConsumerSession& operator=(const ConsumerSession&) = delete;
    static core::Result<std::unique_ptr<ConsumerSession>> start(
        const SessionId& id, const memory::Budget& budget, Deadline deadline);
    [[nodiscard]] State state() const noexcept { return lifecycle_.state(); }
    [[nodiscard]] std::uint32_t epoch() const noexcept { return epoch_; }
    // Migration engine only, after a validated COMMIT/ACK.
    void commit_epoch(std::uint32_t epoch) noexcept { epoch_=epoch; }
    [[nodiscard]] const Identity& identity() const noexcept { return identity_; }
    [[nodiscard]] ControlChannel* control() noexcept { return control_.get(); }
    core::Result<void> mark_running();
    // M04-only control session; no data plane yet. Future runtime drains DATA/EOS
    // before calling acknowledge_shutdown with the received control frame.
    core::Result<void> await_shutdown(Deadline deadline);
    core::Result<void> acknowledge_shutdown(const protocol::FrameView& frame, Deadline deadline);
    void abort() noexcept;
private:
    ConsumerSession() = default;
    Identity identity_{};
    Lifecycle lifecycle_;
    std::uint32_t epoch_=initial_epoch;
    std::unique_ptr<ControlChannel> control_;
};
}
