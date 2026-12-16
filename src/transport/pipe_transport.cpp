#include "wire.hpp"
#include "kernivex/io/completion_port.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace kernivex::transport::detail {
namespace {
std::wstring pipe_name(const process::SessionId& id, std::uint32_t epoch) {
    return L"\\\\.\\pipe\\kernivex-" + process::id_hex(id) + L"-data-" + std::to_wstring(epoch);
}
[[noreturn]] void fatal_pending() noexcept {
    std::fputs("KERNIVEX: data pipe operation not retired; terminating this run\n", stderr);
    std::fflush(stderr);
    (void)::TerminateProcess(::GetCurrentProcess(), exit_code::kRuntimeError);
    std::_Exit(exit_code::kRuntimeError);
}
class Pipe final : public Stream {
public:
    Pipe(core::UniqueHandle pipe, core::UniqueHandle event) : pipe_(std::move(pipe)), event_(std::move(event)) {}
    Offer offer() const noexcept override { return {Kind::pipe, 0, 0}; }
    core::Result<void> accept(DWORD expected, HANDLE peer, const process::SessionToken&, Deadline d) override {
        peer_ = peer;
        if (expired(d)) return timeout("data pipe accept");
        OVERLAPPED op{};
        if (!::ResetEvent(event_.get())) return Error::last_win32("ResetEvent(data pipe)");
        op.hEvent = event_.get();
        if (!::ConnectNamedPipe(pipe_.get(), &op)) {
            const DWORD e = ::GetLastError();
            if (e == ERROR_IO_PENDING) {
                auto r = retire(op, d, "ConnectNamedPipe(data)");
                if (!r) return r.error();
            } else if (e != ERROR_PIPE_CONNECTED) return Error::win32("ConnectNamedPipe(data)", e);
        }
        ULONG pid = 0;
        if (!::GetNamedPipeClientProcessId(pipe_.get(), &pid)) return Error::last_win32("GetNamedPipeClientProcessId(data)");
        if (!expected || expected != pid) return invalid("data pipe client PID mismatch");
        if (peer_exited(peer_, &counters)) return failure("data pipe accept", "child exited");
        return {};
    }
    core::Result<void> enable_iocp() override { return port_.attach(pipe_.get()); }
    core::Result<void> finish(Deadline d) override {
        if (expired(d)) return timeout("data pipe finish");
        // EOS is framed. Do not call unbounded FlushFileBuffers; feedback
        // confirms the consumer delivered all frames before the pipe closes.
        return {};
    }
    void close() noexcept override { pipe_.reset(); event_.reset(); peer_ = nullptr; }
private:
    core::Result<DWORD> retire(OVERLAPPED& op, Deadline d, const char* context) {
        HANDLE handles[]{event_.get(), peer_};
        ++counters.wait_calls;
        const DWORD wait = ::WaitForMultipleObjects(peer_ ? 2u : 1u, handles, FALSE, process::remaining_ms(d));
        const DWORD error = wait == WAIT_FAILED ? ::GetLastError() : ERROR_SUCCESS;
        DWORD bytes = 0;
        if (wait == WAIT_OBJECT_0) {
            ++counters.completion_queries;
            if (::GetOverlappedResult(pipe_.get(), &op, &bytes, FALSE)) { ++counters.wakeups; return bytes; }
            const DWORD e = ::GetLastError();
            if (e != ERROR_IO_PENDING && e != ERROR_IO_INCOMPLETE) return Error::win32(context, e);
        }
        ++counters.cancel_calls;
        (void)::CancelIoEx(pipe_.get(), &op);
        ++counters.wait_calls;
        if (::WaitForSingleObject(event_.get(), 2000) != WAIT_OBJECT_0) fatal_pending();
        ++counters.completion_queries;
        if (!::GetOverlappedResult(pipe_.get(), &op, &bytes, FALSE)) {
            const DWORD e = ::GetLastError();
            if (e == ERROR_IO_PENDING || e == ERROR_IO_INCOMPLETE) fatal_pending();
        }
        if (wait == WAIT_TIMEOUT) return timeout(context);
        if (wait == WAIT_FAILED) return Error::win32(context, error);
        return failure(context, "peer exited or unexpected wait result");
    }
    core::Result<void> transfer(std::span<std::uint8_t> input, std::span<const std::uint8_t> output, Deadline d) override {
        const bool write = !output.empty();
        const auto size = write ? output.size() : input.size();
        const char* context = write ? "WriteFile(data)" : "ReadFile(data)";
        for (std::size_t offset = 0; offset < size;) {
            if (peer_exited(peer_, &counters)) return failure(context, "child exited");
            if (expired(d)) return timeout(context);
            if(port_.attached()) {
                io::Request request{write?std::span<std::uint8_t>{}:input.subspan(offset),write?output.subspan(offset):std::span<const std::uint8_t>{}};
                auto r=port_.run(std::span(&request,1),counters,d,peer_);
                if(!r) {if(!write&&offset&&stream_eof(r.error())) return invalid("truncated frame stream");return r.error();}
                if(!request.transferred) return failure(context,"zero transfer count");
                offset+=request.transferred;continue;
            }
            ++counters.reset_calls;
            if (!::ResetEvent(event_.get())) return Error::last_win32("ResetEvent(data pipe)");
            OVERLAPPED op{}; op.hEvent = event_.get();
            const auto requested = static_cast<DWORD>(size - offset);
            ++counters.submissions;
            if(write) ++counters.write_calls; else ++counters.read_calls;
            const BOOL immediate = write ? ::WriteFile(pipe_.get(), output.data()+offset, requested, nullptr, &op)
                : ::ReadFile(pipe_.get(), input.data()+offset, requested, nullptr, &op);
            DWORD count = 0;
            if (!immediate) {
                const DWORD e = ::GetLastError();
                if (e != ERROR_IO_PENDING) {
                    auto err = Error::win32(context, e);
                    if (!write && offset && stream_eof(err)) return invalid("truncated frame stream");
                    return err;
                }
                auto r = retire(op, d, context);
                if (!r) {
                    if (!write && offset && stream_eof(r.error())) return invalid("truncated frame stream");
                    return r.error();
                }
                count = r.value();
            } else {
                ++counters.completion_queries;
                if (!::GetOverlappedResult(pipe_.get(), &op, &count, FALSE)) {
                    const DWORD e = ::GetLastError();
                    if (e != ERROR_IO_PENDING && e != ERROR_IO_INCOMPLETE) {
                        auto err = Error::win32(context, e);
                        if (!write && offset && stream_eof(err)) return invalid("truncated frame stream");
                        return err;
                    }
                    auto r = retire(op, d, context);
                    if (!r) {
                        if (!write && offset && stream_eof(r.error())) return invalid("truncated frame stream");
                        return r.error();
                    }
                    count = r.value();
                }
            }
            ++counters.completions;
            if (!count || count > requested) return failure(context, "zero or invalid transfer count");
            offset += count;
        }
        return {};
    }
    core::UniqueHandle pipe_, event_;
    io::CompletionPort port_;
    HANDLE peer_ = nullptr; // borrowed from ProducerSession
};
core::Result<std::unique_ptr<Wire>> make_pipe(core::UniqueHandle pipe) {
    core::UniqueHandle event(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!event) return Error::last_win32("CreateEventW(data pipe)");
    return std::unique_ptr<Wire>(new Pipe(std::move(pipe), std::move(event)));
}
}
core::Result<std::unique_ptr<Wire>> pipe_listen(const process::SessionId& id, std::uint32_t epoch) {
    auto security = process::CurrentUserSecurity::create();
    if (!security) return security.error();
    auto sa = security.value().attributes();
    const auto name = pipe_name(id, epoch);
    core::UniqueHandle pipe(::CreateNamedPipeW(name.c_str(),
        PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1, static_cast<DWORD>(protocol::max_frame), static_cast<DWORD>(protocol::max_frame), 0, &sa));
    if (!pipe) return Error::last_win32("CreateNamedPipeW(data)");
    return make_pipe(std::move(pipe));
}
core::Result<std::unique_ptr<Wire>> pipe_connect(const process::SessionId& id, std::uint32_t epoch, Deadline d) {
    const auto name = pipe_name(id, epoch);
    while (!expired(d)) {
        core::UniqueHandle pipe(::CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
            OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr));
        if (pipe) return make_pipe(std::move(pipe));
        const DWORD e = ::GetLastError();
        if (e != ERROR_PIPE_BUSY && e != ERROR_FILE_NOT_FOUND) return Error::win32("CreateFileW(data)", e);
        ::Sleep(std::min<DWORD>(10, process::remaining_ms(d)));
    }
    return timeout("connect data pipe");
}
}
