#include "kernivex/process/control_channel.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <stdexcept>

namespace kernivex::process {
namespace {
using core::Error;
Error timeout(const char* operation) { return Error::kernivex(operation, "deadline exceeded", exit_code::kTimeout); }
Error integrity(const char* detail) { return Error::kernivex("control protocol", detail, exit_code::kIntegrityFailure); }
Error disconnected() { return Error::kernivex("control pipe", "not connected or closed", exit_code::kRuntimeError); }
[[noreturn]] void fatal_pending() noexcept {
    // Do not unwind stack or reuse a borrowed slot while Windows might still
    // access it. One operation per channel; exceptional failure ends the run
    // rather than accumulating abandoned operations. Parent job closes on exit.
    std::fputs("KERNIVEX: control I/O not retired after cancellation; terminating run safely\n", stderr);
    std::fflush(stderr);
    // Exit only this process, without unwinding active I/O storage.
    (void)::TerminateProcess(::GetCurrentProcess(), exit_code::kRuntimeError);
    std::_Exit(exit_code::kRuntimeError);
}
// The caller has exactly one submitted operation and a dedicated manual-reset
// event. No allocation or throwing work is permitted until retirement is known.
// When the wait fails, cancel and drain even if CancelIoEx reports ERROR_NOT_FOUND.
core::Result<DWORD> retire(HANDLE pipe, OVERLAPPED& operation, HANDLE peer,
                          Deadline deadline, const char* context) {
    HANDLE handles[2] = {operation.hEvent, peer};
    const DWORD wait = ::WaitForMultipleObjects(peer ? 2u : 1u, handles, FALSE, remaining_ms(deadline));
    const DWORD wait_error = wait == WAIT_FAILED ? ::GetLastError() : ERROR_SUCCESS;
    if (wait == WAIT_OBJECT_0) {
        DWORD bytes = 0;
        if (::GetOverlappedResult(pipe, &operation, &bytes, FALSE)) return bytes;
        const DWORD error = ::GetLastError();
        if (error != ERROR_IO_INCOMPLETE && error != ERROR_IO_PENDING)
            return Error::win32(context, error);
        // Unexpected incomplete status: cancel and prove retirement below.
    }
    (void)::CancelIoEx(pipe, &operation);
    if (::WaitForSingleObject(operation.hEvent, 2000) != WAIT_OBJECT_0) fatal_pending();
    DWORD bytes = 0;
    if (!::GetOverlappedResult(pipe, &operation, &bytes, FALSE)) {
        const DWORD error = ::GetLastError();
        if (error == ERROR_IO_INCOMPLETE || error == ERROR_IO_PENDING) fatal_pending();
        // ERROR_OPERATION_ABORTED, normal completion and other final errors
        // all retire the operation. The original wait outcome remains decisive.
    }
    if (wait == WAIT_TIMEOUT) return timeout(context);
    if (peer && wait == WAIT_OBJECT_0 + 1)
        return Error::kernivex(context, "child exited before control connection completed", exit_code::kRuntimeError);
    if (wait == WAIT_FAILED) return Error::win32(context, wait_error);
    return Error::kernivex(context, "unexpected completion event state", exit_code::kRuntimeError);
}
}
ControlChannel::ControlChannel(core::UniqueHandle handle, const memory::Budget& budget, bool connected)
    : pipe_(std::move(handle)), pool_(budget, 1), connected_(connected) {
    if (pool_.acquire(lease_) != memory::Flow::ok) throw std::bad_alloc();
}
core::Result<std::unique_ptr<ControlChannel>> ControlChannel::make(
        core::UniqueHandle handle, const memory::Budget& budget, bool connected) {
    try {
        return std::unique_ptr<ControlChannel>(new ControlChannel(std::move(handle), budget, connected));
    } catch (const std::bad_alloc&) {
        return Error::kernivex("control channel", "insufficient buffer budget", exit_code::kRuntimeError);
    }
}
core::Result<std::unique_ptr<ControlChannel>> ControlChannel::listen(
        const SessionId& id, const memory::Budget& budget) {
    auto security = CurrentUserSecurity::create();
    if (!security) return security.error();
    auto sa = security.value().attributes();
    const auto name = control_name(id);
    core::UniqueHandle pipe(::CreateNamedPipeW(name.c_str(),
        PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1, static_cast<DWORD>(protocol::max_frame), static_cast<DWORD>(protocol::max_frame),
        0, &sa));
    if (!pipe) return Error::last_win32("CreateNamedPipeW(control)");
    return make(std::move(pipe), budget, false);
}
core::Result<std::unique_ptr<ControlChannel>> ControlChannel::connect(
        const SessionId& id, const memory::Budget& budget, Deadline deadline) {
    const auto name = control_name(id);
    while (remaining_ms(deadline) != 0) {
        core::UniqueHandle pipe(::CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE,
            0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr));
        if (pipe) return make(std::move(pipe), budget, true);
        const DWORD error = ::GetLastError();
        if (error != ERROR_PIPE_BUSY && error != ERROR_FILE_NOT_FOUND)
            return Error::win32("CreateFileW(control)", error);
        ::Sleep(std::min<DWORD>(10, remaining_ms(deadline)));
    }
    return timeout("connect control pipe");
}
core::Result<void> ControlChannel::accept(DWORD expected_pid, HANDLE child, Deadline deadline) {
    if (!pipe_ || connected_ || expected_pid == 0)
        return Error::kernivex("control accept", "invalid listening state", exit_code::kRuntimeError);
    if (remaining_ms(deadline) == 0) { close(); return timeout("ConnectNamedPipe"); }
    core::UniqueHandle event(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!event) { auto error = Error::last_win32("CreateEventW(control)"); close(); return error; }
    OVERLAPPED operation{};
    operation.hEvent = event.get();
    if (!::ConnectNamedPipe(pipe_.get(), &operation)) {
        const DWORD error = ::GetLastError();
        if (error == ERROR_IO_PENDING) {
            auto completed = retire(pipe_.get(), operation, child, deadline, "ConnectNamedPipe(control)");
            if (!completed) { close(); return completed.error(); }
        } else if (error != ERROR_PIPE_CONNECTED) {
            close(); return Error::win32("ConnectNamedPipe(control)", error);
        }
    }
    ULONG pid = 0;
    if (!::GetNamedPipeClientProcessId(pipe_.get(), &pid)) {
        auto error = Error::last_win32("GetNamedPipeClientProcessId"); close(); return error;
    }
    if (pid != expected_pid) { close(); return integrity("control client PID mismatch"); }
    if (child && ::WaitForSingleObject(child, 0) == WAIT_OBJECT_0) {
        close(); return Error::kernivex("control accept", "child exited", exit_code::kRuntimeError);
    }
    connected_ = true;
    return {};
}
core::Result<void> ControlChannel::transfer(std::span<std::uint8_t> bytes, bool write, Deadline deadline) {
    const char* context = write ? "WriteFile(control)" : "ReadFile(control)";
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        if (remaining_ms(deadline) == 0) return timeout(context);
        core::UniqueHandle event(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
        if (!event) return Error::last_win32("CreateEventW(control)");
        OVERLAPPED operation{};
        operation.hEvent = event.get();
        DWORD requested = static_cast<DWORD>(bytes.size() - offset);
        DWORD transferred = 0;
        const BOOL immediate = write
            ? ::WriteFile(pipe_.get(), bytes.data() + offset, requested, nullptr, &operation)
            : ::ReadFile(pipe_.get(), bytes.data() + offset, requested, nullptr, &operation);
        if (!immediate) {
            const DWORD error = ::GetLastError();
            if (error != ERROR_IO_PENDING) return Error::win32(context, error);
            auto completed = retire(pipe_.get(), operation, nullptr, deadline, context);
            if (!completed) return completed.error();
            transferred = completed.value();
        } else {
            // TRUE means the operation completed synchronously. Get the byte count.
            if (!::GetOverlappedResult(pipe_.get(), &operation, &transferred, FALSE)) {
                const DWORD error = ::GetLastError();
                if (error == ERROR_IO_INCOMPLETE || error == ERROR_IO_PENDING) {
                    auto completed = retire(pipe_.get(), operation, nullptr, deadline, context);
                    if (!completed) return completed.error();
                    transferred = completed.value();
                } else return Error::win32(context, error);
            }
        }
        if (transferred == 0 || transferred > requested)
            return Error::kernivex(context, "peer closed or invalid transfer length", exit_code::kRuntimeError);
        offset += transferred;
    }
    return {};
}
core::Result<void> ControlChannel::send(protocol::Type type, std::uint32_t epoch,
        std::span<const std::uint8_t> payload, Deadline deadline) {
    if (!connected_) return disconnected();
    if (sent_ == std::numeric_limits<std::uint64_t>::max() || epoch == 0) {
        close(); return integrity("control sequence exhausted or zero epoch");
    }
    auto bytes = lease_.storage();
    auto encoded = protocol::encode(protocol::Channel::control, {type, epoch, sent_ + 1, 0}, payload, bytes);
    if (!encoded) { close(); return encoded.error(); }
    auto result = transfer(bytes.first(encoded.value()), true, deadline);
    if (!result) { close(); return result.error(); }
    ++sent_;
    return {};
}
core::Result<protocol::FrameView> ControlChannel::receive(Deadline deadline) {
    if (!connected_) return disconnected();
    auto bytes = lease_.storage();
    auto result = transfer(bytes.first(protocol::header_size), false, deadline);
    if (!result) { close(); return result.error(); }
    auto header = protocol::decode_header(protocol::Channel::control, bytes.first(protocol::header_size));
    if (!header) { close(); return header.error(); }
    const auto size = header.value().length;
    result = transfer(bytes.subspan(protocol::header_size, size), false, deadline);
    if (!result) { close(); return result.error(); }
    auto frame = protocol::decode(protocol::Channel::control, bytes.first(protocol::header_size + size));
    if (!frame) { close(); return frame.error(); }
    if (received_ == std::numeric_limits<std::uint64_t>::max() ||
        frame.value().fields.sequence != received_ + 1 || frame.value().fields.epoch == 0) {
        close(); return integrity("control sequence or epoch invalid");
    }
    ++received_;
    return frame;
}
void ControlChannel::close() noexcept {
    // Single owner, no in-flight operations at every call site.
    connected_ = false;
    pipe_.reset();
    lease_.reset();
    pool_.close();
}
}
