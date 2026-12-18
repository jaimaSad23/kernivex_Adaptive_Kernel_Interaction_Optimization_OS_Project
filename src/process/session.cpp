#include "kernivex/process/session.hpp"
#include <algorithm>
#include <cstdio>

namespace kernivex::process {
namespace {
using core::Error;
using protocol::Type;
Error invalid(const char* detail) { return Error::kernivex("session control", detail, exit_code::kIntegrityFailure); }
Error bad_state() { return Error::kernivex("session lifecycle", "invalid transition", exit_code::kRuntimeError); }
bool matches(const protocol::FrameView& frame, Type type, std::size_t length) {
    return frame.fields.type == type && frame.fields.epoch == initial_epoch && frame.payload.size() == length;
}
// Fixed-size comparison: do not emit tokens in logs or errors.
bool equal_bytes(std::span<const std::uint8_t> a, std::span<const std::uint8_t> b) {
    if (a.size() != b.size()) return false;
    unsigned diff = 0;
    for (std::size_t i = 0; i < a.size(); ++i) diff |= a[i] ^ b[i];
    return diff == 0;
}
}
core::Result<void> Lifecycle::advance(State next) {
    // READY -> DRAINING is used by a control-only session with zero application
    // data, so the M04 diagnostic does not pretend a data transport exists.
    const bool allowed = (next == State::aborting && state_ != State::closed && state_ != State::aborting) ||
        (state_ == State::init && next == State::spawned) ||
        (state_ == State::spawned && next == State::handshake) ||
        (state_ == State::handshake && next == State::ready) ||
        (state_ == State::ready && (next == State::running || next == State::draining)) ||
        (state_ == State::running && next == State::draining) ||
        ((state_ == State::draining || state_ == State::aborting) && next == State::closed);
    if (!allowed) return bad_state();
    state_ = next;
    return {};
}
HelloPayload hello_payload(const Identity& identity) noexcept {
    HelloPayload payload{};
    std::copy(identity.id.begin(), identity.id.end(), payload.begin());
    std::copy(identity.token.begin(), identity.token.end(), payload.begin() + 16);
    return payload;
}
core::Result<Identity> decode_hello(const protocol::FrameView& frame, const SessionId& expected) {
    if (!matches(frame, Type::hello, 32) || !equal_bytes(frame.payload.first(16), expected))
        return invalid("invalid HELLO identity, epoch, type or size");
    Identity result;
    result.id = expected;
    std::copy(frame.payload.begin() + 16, frame.payload.end(), result.token.begin());
    return result;
}
core::Result<void> validate_hello_ack(const protocol::FrameView& frame, const Identity& expected) {
    const auto payload = hello_payload(expected);
    if (!matches(frame, Type::hello_ack, payload.size()) || !equal_bytes(frame.payload, payload))
        return invalid("invalid HELLO_ACK identity, token, epoch, type or size");
    return {};
}
core::Result<void> validate_shutdown(const protocol::FrameView& frame, Type expected_type,
                                      const SessionId& expected, std::uint32_t epoch) {
    if ((expected_type != Type::shutdown && expected_type != Type::shutdown_ack) ||
        (frame.fields.type != expected_type || frame.fields.epoch != epoch || frame.payload.size() != expected.size()) || !equal_bytes(frame.payload, expected))
        return invalid("invalid shutdown frame");
    return {};
}
core::Result<std::unique_ptr<ProducerSession>> ProducerSession::start(
        const std::filesystem::path& consumer_exe, const memory::Budget& budget, Deadline deadline) {
    auto session = std::unique_ptr<ProducerSession>(new ProducerSession());
    auto identity = new_identity();
    if (!identity) return identity.error();
    session->identity_ = identity.value();
    auto server = ControlChannel::listen(session->identity_.id, budget);
    if (!server) return server.error();
    session->control_ = std::move(server).value();
    auto child = ChildProcess::spawn(consumer_exe, session->identity_.id);
    if (!child) return child.error();
    session->child_ = std::move(child).value();
    auto step = session->lifecycle_.advance(State::spawned);
    if (!step) return step.error();
    step = session->control_->accept(session->child_->pid(), session->child_->handle(), deadline);
    if (!step) return step.error();
    step = session->lifecycle_.advance(State::handshake);
    if (!step) return step.error();
    const auto payload = hello_payload(session->identity_);
    step = session->control_->send(Type::hello, initial_epoch, payload, deadline);
    if (!step) return step.error();
    auto frame = session->control_->receive(deadline);
    if (!frame) return frame.error();
    step = validate_hello_ack(frame.value(), session->identity_);
    if (!step) return step.error();
    step = session->lifecycle_.advance(State::ready);
    if (!step) return step.error();
    return session;
}
core::Result<void> ProducerSession::mark_running() { return lifecycle_.advance(State::running); }
core::Result<void> ProducerSession::abort() {
    if (state() == State::closed) return {};
    if (state() != State::aborting) {
        auto step = lifecycle_.advance(State::aborting);
        if (!step) return step.error();
    }
    control_.reset();
    core::Result<void> result;
    if (child_) result = child_->terminate(after(std::chrono::seconds(2)));
    child_.reset(); // job close remains fallback even if termination failed
    (void)lifecycle_.advance(State::closed);
    return result;
}
core::Result<void> ProducerSession::shutdown(Deadline deadline) {
    if (state() == State::closed) return {};
    if (state() != State::ready && state() != State::running) return bad_state();
    auto failure = [this](Error error) -> core::Result<void> {
        auto cleanup = abort();
        if (!cleanup) error.with_detail("child cleanup also failed: " + cleanup.error().to_string());
        return error;
    };
    auto step = lifecycle_.advance(State::draining);
    if (!step) return failure(step.error());
    step = control_->send(Type::shutdown, epoch_, identity_.id, deadline);
    if (!step) return failure(step.error());
    auto frame = control_->receive(deadline);
    if (!frame) return failure(frame.error());
    step = validate_shutdown(frame.value(), Type::shutdown_ack, identity_.id, epoch_);
    if (!step) return failure(step.error());
    auto exit = child_->wait(deadline);
    if (!exit) return failure(exit.error());
    if (exit.value() != 0)
        return failure(Error::kernivex("child exit", "nonzero exit code " + std::to_string(exit.value()), exit_code::kRuntimeError));
    control_.reset();
    child_.reset();
    return lifecycle_.advance(State::closed);
}
ProducerSession::~ProducerSession() {
    // Never throw from a destructor. ChildProcess's non-allocating destructor
    // handles emergency termination; member order keeps pipe closure first.
    control_.reset();
    child_.reset();
    ::SecureZeroMemory(identity_.token.data(), identity_.token.size());
}
core::Result<std::unique_ptr<ConsumerSession>> ConsumerSession::start(
        const SessionId& id, const memory::Budget& budget, Deadline deadline) {
    auto session = std::unique_ptr<ConsumerSession>(new ConsumerSession());
    auto step = session->lifecycle_.advance(State::spawned);
    if (!step) return step.error();
    auto channel = ControlChannel::connect(id, budget, deadline);
    if (!channel) return channel.error();
    session->control_ = std::move(channel).value();
    step = session->lifecycle_.advance(State::handshake);
    if (!step) return step.error();
    auto frame = session->control_->receive(deadline);
    if (!frame) return frame.error();
    auto identity = decode_hello(frame.value(), id);
    if (!identity) return identity.error();
    session->identity_ = identity.value();
    const auto payload = hello_payload(session->identity_);
    step = session->control_->send(Type::hello_ack, initial_epoch, payload, deadline);
    if (!step) return step.error();
    step = session->lifecycle_.advance(State::ready);
    if (!step) return step.error();
    return session;
}
core::Result<void> ConsumerSession::mark_running() { return lifecycle_.advance(State::running); }
core::Result<void> ConsumerSession::await_shutdown(Deadline deadline) {
    if (state() != State::ready && state() != State::running) return bad_state();
    auto frame = control_->receive(deadline);
    if (!frame) { auto error = frame.error(); abort(); return error; }
    return acknowledge_shutdown(frame.value(), deadline);
}
core::Result<void> ConsumerSession::acknowledge_shutdown(const protocol::FrameView& frame, Deadline deadline) {
    if (state() != State::ready && state() != State::running) return bad_state();
    auto step = validate_shutdown(frame, Type::shutdown, identity_.id, epoch_);
    if (!step) { abort(); return step.error(); }
    step = lifecycle_.advance(State::draining);
    if (!step) { abort(); return step.error(); }
    step = control_->send(Type::shutdown_ack, epoch_, identity_.id, deadline);
    if (!step) { abort(); return step.error(); }
    control_.reset();
    return lifecycle_.advance(State::closed);
}
void ConsumerSession::abort() noexcept {
    // Valid transitions here cannot allocate. No pending I/O survives a channel call.
    if (state() != State::closed) {
        if (state() != State::aborting) (void)lifecycle_.advance(State::aborting);
        control_.reset();
        (void)lifecycle_.advance(State::closed);
    }
}
ConsumerSession::~ConsumerSession() {
    control_.reset();
    ::SecureZeroMemory(identity_.token.data(), identity_.token.size());
}
}
