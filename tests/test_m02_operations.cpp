// KERNIVEX - M02 tests: asynchronous operation ownership and lifecycle.
#include "test_framework.hpp"

#include "kernivex/core/handle.hpp"
#include "kernivex/core/log.hpp"
#include "kernivex/io/overlapped_op.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <string>
#include <vector>

using kernivex::io::OperationRegistry;
using kernivex::io::OperationState;
using kernivex::io::OverlappedOperation;

KX_TEST(unit_op_valid_lifecycle) {
    OverlappedOperation op(4096);
    KX_CHECK(op.state() == OperationState::Free);
    KX_CHECK(op.create_event() && op.event() != nullptr);
    KX_CHECK(op.overlapped()->hEvent == op.event());
    KX_CHECK(op.prepare(0x1'0000'0010ull, 4096));
    KX_CHECK(op.state() == OperationState::Prepared);
    KX_CHECK(op.overlapped()->Offset == 0x10 && op.overlapped()->OffsetHigh == 0x1);
    KX_CHECK(op.overlapped()->hEvent == op.event());  // prepare keeps the event
    KX_CHECK(op.buffer().size() == 4096);
    std::memset(op.buffer().data(), 0xAB, 4096);
    KX_CHECK(op.mark_submitted() && op.in_flight());
    KX_CHECK(op.record_completion(0, 4096));
    KX_CHECK(op.state() == OperationState::Completed && !op.in_flight());
    KX_CHECK(op.result().size() == 4096 && op.result()[0] == std::byte{0xAB});
    KX_CHECK(op.retire() && op.state() == OperationState::Retired);
    KX_CHECK(op.result().empty());

    // Reuse after retirement, then an immediate submission failure.
    KX_CHECK(op.prepare(0, 128));
    KX_CHECK(op.mark_submit_failed(ERROR_ACCESS_DENIED));
    KX_CHECK(op.state() == OperationState::Retired && op.completion_error() == ERROR_ACCESS_DENIED);
    KX_CHECK(op.violations() == 0);
}

KX_TEST(unit_op_invalid_transitions_and_duplicates) {
    OverlappedOperation op(64);
    KX_CHECK(!op.mark_submitted());   // Free -> Submitted is illegal
    KX_CHECK(!op.retire());           // nothing to retire
    KX_CHECK(!op.record_completion(0, 0));  // no completion without submission
    KX_CHECK(op.duplicate_completions() == 0);
    KX_CHECK(!op.prepare(0, 65));     // longer than the buffer
    KX_CHECK(op.violations() == 4);

    KX_CHECK(op.prepare(0, 64) && op.mark_submitted());
    KX_CHECK(!op.prepare(0, 64));     // cannot re-prepare while in flight (IO-I1)
    KX_CHECK(op.buffer().empty());    // buffer refused while in flight (IO-I1)
    KX_CHECK(op.last_violation().find("in flight") != std::string::npos);
    KX_CHECK(!op.create_event());     // event cannot change while in flight
    KX_CHECK(op.record_completion(0, 64));
    KX_CHECK(!op.record_completion(0, 64));  // duplicate completion (IO-I2)
    KX_CHECK(op.duplicate_completions() == 1);
    KX_CHECK(op.retire());
    KX_CHECK(!op.record_completion(0, 64));  // completion after retirement
    KX_CHECK(op.duplicate_completions() == 2);

    OverlappedOperation over(16);
    KX_CHECK(over.prepare(0, 16) && over.mark_submitted());
    KX_CHECK(over.record_completion(0, 32));  // more bytes than submitted: clamped + violation
    KX_CHECK(over.bytes_transferred() == 16 && over.violations() == 1);
}

KX_TEST(unit_op_cancel_is_not_retirement) {
    OverlappedOperation op(32);
    KX_CHECK(op.prepare(0, 32) && op.mark_submitted());
    KX_CHECK(op.record_cancel_request(true, 0));
    KX_CHECK(op.state() == OperationState::CancelRequested);
    KX_CHECK(op.in_flight());                // still owned by Windows
    KX_CHECK(!op.retire());                  // a cancel REQUEST is not retirement
    KX_CHECK(op.buffer().empty());
    KX_CHECK(!op.record_cancel_request(true, 0));  // only one cancel request per submission
    KX_CHECK(op.record_completion(ERROR_OPERATION_ABORTED, 0));  // the final status arrives
    KX_CHECK(op.was_cancelled() && op.cancel_requested() && op.cancel_request_succeeded());
    KX_CHECK(op.retire());

    // The cancel request can fail with ERROR_NOT_FOUND (already completing);
    // the final status is then the operation's own result.
    OverlappedOperation late(32);
    KX_CHECK(late.prepare(0, 32) && late.mark_submitted());
    KX_CHECK(late.record_cancel_request(false, ERROR_NOT_FOUND));
    KX_CHECK(late.in_flight());
    KX_CHECK(late.record_completion(0, 32));
    KX_CHECK(!late.was_cancelled() && late.cancel_error() == ERROR_NOT_FOUND && late.completion_error() == 0);
}

KX_TEST(unit_registry_lookup_release_and_capacity) {
    OperationRegistry registry(2);
    OverlappedOperation* a = registry.acquire(128);
    OverlappedOperation* b = registry.acquire(128);
    KX_CHECK(a != nullptr && b != nullptr && a != b);
    KX_CHECK(registry.acquire(128) == nullptr);  // bounded
    KX_CHECK(registry.find(a->overlapped()) == a && registry.find(b->overlapped()) == b);
    OVERLAPPED stranger{};
    KX_CHECK(registry.find(&stranger) == nullptr);  // unknown completion packets are recognised

    KX_CHECK(a->prepare(0, 128) && a->mark_submitted());
    KX_CHECK(registry.in_flight_count() == 1);
    KX_CHECK(!registry.release(a));  // never free an in-flight operation
    KX_CHECK(registry.size() == 2);
    KX_CHECK(a->record_completion(0, 128) && a->retire());
    KX_CHECK(registry.release(a));
    KX_CHECK(!registry.release(a));  // already released / unknown
    KX_CHECK(registry.size() == 1);
    KX_CHECK(registry.acquire(64) != nullptr);
    KX_CHECK(registry.in_flight_count() == 0 && registry.quarantined_count() == 0);
}

KX_TEST(unit_registry_shutdown_quarantines_in_flight) {
    std::vector<std::string> logged;
    kernivex::core::set_log_sink([&logged](std::string_view line) { logged.emplace_back(line); });

    const std::size_t process_before = OperationRegistry::process_quarantined_total();
    OverlappedOperation* stuck = nullptr;
    {
        OperationRegistry registry(3);
        OverlappedOperation* finishes = registry.acquire(16);
        stuck = registry.acquire(16);
        OverlappedOperation* idle = registry.acquire(16);
        KX_CHECK(finishes && stuck && idle);
        KX_CHECK(finishes->prepare(0, 16) && finishes->mark_submitted());
        KX_CHECK(stuck->prepare(0, 16) && stuck->mark_submitted());
        KX_CHECK(idle->prepare(0, 16));  // prepared, never submitted

        int drain_calls = 0;
        const OperationRegistry::ShutdownReport report = registry.shutdown(
            std::chrono::milliseconds(50),
            [](OverlappedOperation& op) { op.record_cancel_request(true, 0); },
            [&](unsigned long remaining_ms) {
                ++drain_calls;
                if (drain_calls == 1) {
                    return finishes->record_completion(ERROR_OPERATION_ABORTED, 0);
                }
                ::Sleep(std::min<unsigned long>(remaining_ms, 5));  // "stuck" never completes
                return false;
            });
        KX_CHECK(report.cancel_requests == 2);
        KX_CHECK(report.completed == 1);
        KX_CHECK(report.released == 2);     // the finished one and the idle one
        KX_CHECK(report.quarantined == 1);  // the stuck one: deliberately NOT freed
        KX_CHECK(!report.clean());
        KX_CHECK(registry.size() == 0 && registry.quarantined_count() == 1);
    }
    kernivex::core::set_log_sink({});
    // The quarantined operation's memory is still valid (it was never freed).
    KX_CHECK(stuck->state() == OperationState::CancelRequested);
    KX_CHECK(OperationRegistry::process_quarantined_total() == process_before + 1);
    KX_CHECK(!logged.empty() && logged.back().find("quarantined") != std::string::npos);
}

namespace {

std::wstring temp_path(const wchar_t* tag) {
    wchar_t directory[MAX_PATH + 2] = {};
    const DWORD length = ::GetTempPathW(MAX_PATH + 1, directory);
    LARGE_INTEGER now{};
    ::QueryPerformanceCounter(&now);
    return std::wstring(directory, length) + L"kernivex-m02-" + tag + L"-" + std::to_wstring(::GetCurrentProcessId()) +
           L"-" + std::to_wstring(now.QuadPart) + L".tmp";
}

}  // namespace

KX_TEST(os_op_real_cancel_of_pending_connect) {
    LARGE_INTEGER now{};
    ::QueryPerformanceCounter(&now);
    const std::wstring name = L"\\\\.\\pipe\\kernivex-m02-cancel-" + std::to_wstring(::GetCurrentProcessId()) + L"-" +
                              std::to_wstring(now.QuadPart);
    kernivex::core::UniqueHandle pipe(::CreateNamedPipeW(
        name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 4096, 4096, 0, nullptr));
    KX_CHECK(pipe.valid());

    // The registry is declared AFTER the pipe, so it is destroyed FIRST: if the
    // operation were somehow still in flight, it would be quarantined, never freed.
    OperationRegistry registry(1);
    OverlappedOperation* op = registry.acquire(0);
    KX_CHECK(op != nullptr && op->create_event() && op->prepare(0, 0));

    const BOOL connected = ::ConnectNamedPipe(pipe.get(), op->overlapped());
    const DWORD connect_error = connected ? 0 : ::GetLastError();
    KX_CHECK_MSG(!connected && connect_error == ERROR_IO_PENDING, "expected a pending connect");
    KX_CHECK(op->mark_submitted());

    const BOOL cancel = ::CancelIoEx(pipe.get(), op->overlapped());
    const DWORD cancel_error = cancel ? 0 : ::GetLastError();
    KX_CHECK(op->record_cancel_request(cancel != FALSE, cancel_error));
    KX_CHECK(op->in_flight());  // requested, not yet completed

    DWORD bytes = 0;
    const BOOL finished = ::GetOverlappedResultEx(pipe.get(), op->overlapped(), &bytes, 5000, FALSE);
    const DWORD final_error = finished ? 0 : ::GetLastError();
    KX_CHECK_MSG(final_error != WAIT_TIMEOUT && final_error != ERROR_IO_INCOMPLETE,
                 "cancelled operation did not complete within 5 s");
    KX_CHECK(op->record_completion(final_error, bytes));
    KX_CHECK_MSG(op->was_cancelled(), "final status " + std::to_string(final_error) + ", expected 995");
    KX_CHECK(op->cancel_request_succeeded());
    KX_CHECK(op->retire() && registry.release(op));
}

KX_TEST(os_op_real_overlapped_file_read) {
    constexpr std::size_t kBytes = 8192;
    std::vector<unsigned char> pattern(kBytes);
    for (std::size_t index = 0; index < kBytes; ++index) {
        pattern[index] = static_cast<unsigned char>((index * 31u + 7u) & 0xFFu);
    }
    const std::wstring path = temp_path(L"read");
    {
        kernivex::core::UniqueHandle writer(::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                                          FILE_ATTRIBUTE_TEMPORARY, nullptr));
        KX_CHECK(writer.valid());
        DWORD written = 0;
        KX_CHECK(::WriteFile(writer.get(), pattern.data(), static_cast<DWORD>(kBytes), &written, nullptr) != FALSE);
        KX_CHECK(written == kBytes);
    }
    struct Remove {
        std::wstring p;
        ~Remove() { ::DeleteFileW(p.c_str()); }
    } remove_file{path};

    kernivex::core::UniqueHandle reader(::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                                      OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr));
    KX_CHECK(reader.valid());
    OperationRegistry registry(1);
    OverlappedOperation* op = registry.acquire(kBytes);
    KX_CHECK(op != nullptr && op->create_event() && op->prepare(0, kBytes));

    const BOOL started = ::ReadFile(reader.get(), op->io_buffer(), static_cast<DWORD>(op->io_length()), nullptr,
                                    op->overlapped());
    const DWORD start_error = started ? 0 : ::GetLastError();
    if (!started && start_error != ERROR_IO_PENDING) {
        KX_CHECK(op->mark_submit_failed(start_error));
        KX_CHECK_MSG(false, "ReadFile failed at once with error " + std::to_string(start_error));
    }
    KX_CHECK(op->mark_submitted());  // TRUE or ERROR_IO_PENDING: one completion will follow

    DWORD bytes = 0;
    const BOOL finished = ::GetOverlappedResultEx(reader.get(), op->overlapped(), &bytes, 5000, FALSE);
    const DWORD final_error = finished ? 0 : ::GetLastError();
    KX_CHECK_MSG(finished != FALSE, "overlapped read did not complete: error " + std::to_string(final_error));
    KX_CHECK(op->record_completion(final_error, bytes));
    KX_CHECK(op->result().size() == kBytes);
    KX_CHECK(std::memcmp(op->result().data(), pattern.data(), kBytes) == 0);
    KX_CHECK(op->retire() && registry.release(op));
}
