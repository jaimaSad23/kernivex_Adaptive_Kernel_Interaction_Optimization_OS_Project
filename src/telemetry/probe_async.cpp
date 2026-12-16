// KERNIVEX - OVERLAPPED I/O, CancelIoEx and I/O completion port (IOCP) probes.
//
// Golden rule of asynchronous I/O (architecture.md section 5.3, invariant IO-I1):
// an OVERLAPPED structure and its data buffer must stay valid and untouched
// until Windows reports that the operation is finished. Therefore each
// operation lives on the heap (AsyncOperation). If an operation ever fails to
// finish even after cancellation and a bounded wait, the probe deliberately
// leaks that memory instead of freeing it: a small leak is safe, while freeing
// memory that Windows may still write into would corrupt the program.
#include "probe_internal.hpp"

#include "kernivex/core/handle.hpp"

#include <cstring>
#include <memory>
#include <vector>

namespace kernivex::telemetry {

using core::UniqueHandle;
using namespace detail;

namespace {

struct AsyncOperation {
    OVERLAPPED overlapped{};
    std::vector<unsigned char> buffer;
};

enum class WaitOutcome { Completed, Failed, StillPending };

// Sets the file offset for an OVERLAPPED operation.
void set_offset(OVERLAPPED& overlapped, std::uint64_t offset) {
    overlapped.Offset = static_cast<DWORD>(offset & 0xFFFFFFFFu);
    overlapped.OffsetHigh = static_cast<DWORD>(offset >> 32);
}

// Waits for an event-based OVERLAPPED operation. If it does not finish within
// `timeout_ms`, requests cancellation and waits again (bounded). Returns
// StillPending only if the operation is STILL running after that; the caller
// must then leak the operation (see the file comment).
WaitOutcome wait_or_cancel(HANDLE handle, AsyncOperation& operation, DWORD timeout_ms,
                           DWORD& bytes, DWORD& error) {
    bytes = 0;
    error = 0;
    if (::GetOverlappedResultEx(handle, &operation.overlapped, &bytes, timeout_ms, FALSE)) {
        return WaitOutcome::Completed;
    }
    error = ::GetLastError();
    if (error != WAIT_TIMEOUT && error != ERROR_IO_INCOMPLETE) {
        return WaitOutcome::Failed;  // finished, but with an error
    }
    ::CancelIoEx(handle, &operation.overlapped);
    DWORD cancel_bytes = 0;
    if (::GetOverlappedResultEx(handle, &operation.overlapped, &cancel_bytes, kLongWaitMs, FALSE)) {
        return WaitOutcome::Failed;  // completed late; report the original timeout
    }
    const DWORD after_cancel = ::GetLastError();
    if (after_cancel == WAIT_TIMEOUT || after_cancel == ERROR_IO_INCOMPLETE) {
        return WaitOutcome::StillPending;
    }
    return WaitOutcome::Failed;  // cancelled (ERROR_OPERATION_ABORTED) - memory is free to reuse
}

std::unique_ptr<AsyncOperation> make_event_operation(std::size_t size, std::uint64_t offset,
                                                     UniqueHandle& event_owner, DWORD& error) {
    auto operation = std::make_unique<AsyncOperation>();
    operation->buffer.resize(size);
    set_offset(operation->overlapped, offset);
    event_owner.reset(::CreateEventW(nullptr, TRUE /*manual reset*/, FALSE, nullptr));
    if (!event_owner) {
        error = ::GetLastError();
        return nullptr;
    }
    operation->overlapped.hEvent = event_owner.get();
    return operation;
}

UniqueHandle create_overlapped_temp_file(const std::wstring& path, DWORD& error) {
    UniqueHandle file(::CreateFileW(
        path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_OVERLAPPED | FILE_FLAG_DELETE_ON_CLOSE, nullptr));
    if (!file) {
        error = ::GetLastError();
    }
    return file;
}

}  // namespace

// ---------------------------------------------------------------------------
// OVERLAPPED file I/O: one 64 KiB write, then two independent reads in flight
// at the same time (offsets 0 and 32 KiB), each with its own event.
// ---------------------------------------------------------------------------
ProbeResult probe_overlapped_io() {
    ProbeResult result = make_result("overlapped_io", "OVERLAPPED file I/O (FILE_FLAG_OVERLAPPED)");

    constexpr std::size_t kTotal = 64 * 1024;
    constexpr std::size_t kHalf = kTotal / 2;
    DWORD error = 0;

    const std::wstring path = temp_file_path(L"ovl");
    UniqueHandle file = create_overlapped_temp_file(path, error);
    if (!file) {
        set_failed(result, "CreateFileW (temporary overlapped file)", error);
        return result;
    }

    // --- Write ---
    UniqueHandle write_event;
    auto write_op = make_event_operation(kTotal, 0, write_event, error);
    if (!write_op) {
        set_failed(result, "CreateEventW", error);
        return result;
    }
    fill_pattern(write_op->buffer.data(), kTotal, 41);
    const BOOL write_started = ::WriteFile(file.get(), write_op->buffer.data(),
                                           static_cast<DWORD>(kTotal), nullptr,
                                           &write_op->overlapped);
    const DWORD write_start_error = write_started ? 0 : ::GetLastError();
    if (!write_started && write_start_error != ERROR_IO_PENDING) {
        set_failed(result, "WriteFile (overlapped)", write_start_error);
        return result;
    }
    result.facts.push_back(ProbeFact::flag("write_completed_synchronously", write_started != FALSE));

    DWORD bytes = 0;
    WaitOutcome outcome = wait_or_cancel(file.get(), *write_op, kLongWaitMs, bytes, error);
    if (outcome == WaitOutcome::StillPending) {
        write_op.release();  // deliberate leak: Windows may still use this memory
        write_event.release();
        set_failed_message(result, "overlapped write did not finish even after CancelIoEx");
        return result;
    }
    if (outcome == WaitOutcome::Failed) {
        set_failed(result, "overlapped write", error);
        return result;
    }
    if (bytes != kTotal) {
        set_failed_message(result, "overlapped write transferred " + std::to_string(bytes) +
                                       " bytes, expected " + std::to_string(kTotal));
        return result;
    }

    // --- Two reads in flight at once (independent operations, distinct offsets) ---
    UniqueHandle read_event_a;
    UniqueHandle read_event_b;
    auto read_a = make_event_operation(kHalf, 0, read_event_a, error);
    auto read_b = read_a ? make_event_operation(kHalf, kHalf, read_event_b, error) : nullptr;
    if (!read_a || !read_b) {
        set_failed(result, "CreateEventW", error);
        return result;
    }
    int reads_started = 0;
    for (AsyncOperation* operation : {read_a.get(), read_b.get()}) {
        const BOOL started = ::ReadFile(file.get(), operation->buffer.data(),
                                        static_cast<DWORD>(kHalf), nullptr, &operation->overlapped);
        if (!started && ::GetLastError() != ERROR_IO_PENDING) {
            error = ::GetLastError();
            break;
        }
        ++reads_started;
    }
    result.facts.push_back(ProbeFact::i64("reads_in_flight", reads_started));

    // Every read that started must be waited for before its memory is released.
    bool leaked = false;
    bool read_failed = reads_started != 2;
    DWORD read_error = reads_started != 2 ? error : 0;
    std::unique_ptr<AsyncOperation>* reads[] = {&read_a, &read_b};
    UniqueHandle* read_events[] = {&read_event_a, &read_event_b};
    for (int index = 0; index < reads_started; ++index) {
        outcome = wait_or_cancel(file.get(), **reads[index], kLongWaitMs, bytes, error);
        if (outcome == WaitOutcome::StillPending) {
            reads[index]->release();
            read_events[index]->release();
            leaked = true;
        } else if (outcome == WaitOutcome::Failed || bytes != kHalf) {
            read_failed = true;
            read_error = (outcome == WaitOutcome::Failed) ? error : ERROR_HANDLE_EOF;
        }
    }
    if (leaked) {
        set_failed_message(result, "overlapped read did not finish even after CancelIoEx");
        return result;
    }
    if (read_failed) {
        set_failed(result, "overlapped read", read_error);
        return result;
    }

    std::vector<unsigned char> expected(kTotal);
    fill_pattern(expected.data(), kTotal, 41);
    if (std::memcmp(read_a->buffer.data(), expected.data(), kHalf) != 0 ||
        std::memcmp(read_b->buffer.data(), expected.data() + kHalf, kHalf) != 0) {
        set_failed_message(result, "data read back differs from the data written");
        return result;
    }

    set_supported(result,
                  "64 KiB overlapped write verified; two independent overlapped reads in flight "
                  "together returned the correct halves");
    return result;
}

// ---------------------------------------------------------------------------
// CancelIoEx: start an overlapped ConnectNamedPipe that cannot complete (no
// client), cancel it, and confirm it finishes with ERROR_OPERATION_ABORTED.
// ---------------------------------------------------------------------------
ProbeResult probe_cancel_io() {
    ProbeResult result = make_result("cancel_io", "I/O cancellation (CancelIoEx)");

    const std::wstring name = L"\\\\.\\pipe\\kernivex-probe-cancel-" + unique_suffix();
    UniqueHandle pipe(::CreateNamedPipeW(
        name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1, 4096, 4096, 0, nullptr));
    if (!pipe) {
        set_failed(result, "CreateNamedPipeW (overlapped)", ::GetLastError());
        return result;
    }

    DWORD error = 0;
    UniqueHandle event;
    auto operation = make_event_operation(0, 0, event, error);
    if (!operation) {
        set_failed(result, "CreateEventW", error);
        return result;
    }

    if (::ConnectNamedPipe(pipe.get(), &operation->overlapped)) {
        set_failed_message(result, "ConnectNamedPipe completed although no client exists");
        return result;
    }
    const DWORD connect_error = ::GetLastError();
    if (connect_error != ERROR_IO_PENDING) {
        set_failed(result, "ConnectNamedPipe (expected ERROR_IO_PENDING)", connect_error);
        return result;
    }
    result.facts.push_back(ProbeFact::flag("operation_was_pending", true));

    if (!::CancelIoEx(pipe.get(), &operation->overlapped)) {
        const DWORD cancel_error = ::GetLastError();
        // Without a successful cancel the operation may still be pending: do not free it.
        DWORD ignored = 0;
        if (!::GetOverlappedResultEx(pipe.get(), &operation->overlapped, &ignored, 0, FALSE) &&
            ::GetLastError() == ERROR_IO_INCOMPLETE) {
            operation.release();
            event.release();
        }
        set_failed(result, "CancelIoEx", cancel_error);
        return result;
    }

    DWORD bytes = 0;
    const BOOL finished =
        ::GetOverlappedResultEx(pipe.get(), &operation->overlapped, &bytes, kLongWaitMs, FALSE);
    const DWORD final_error = finished ? 0 : ::GetLastError();
    result.facts.push_back(ProbeFact::u64("completion_error", final_error));

    if (!finished && (final_error == WAIT_TIMEOUT || final_error == ERROR_IO_INCOMPLETE)) {
        operation.release();  // still pending after cancel: deliberate leak
        event.release();
        set_failed_message(result, "cancelled operation did not complete within 5 seconds");
        return result;
    }
    if (finished || final_error != ERROR_OPERATION_ABORTED) {
        set_failed_message(result, "cancelled operation finished with error " +
                                       std::to_string(final_error) +
                                       ", expected ERROR_OPERATION_ABORTED (995)");
        return result;
    }

    set_supported(result,
                  "pending overlapped ConnectNamedPipe cancelled and completed with "
                  "ERROR_OPERATION_ABORTED");
    return result;
}

// ---------------------------------------------------------------------------
// IOCP: a posted packet, then a file associated with the port: one write and
// two concurrent reads, every completion dequeued and matched to its OVERLAPPED.
// ---------------------------------------------------------------------------
ProbeResult probe_iocp() {
    ProbeResult result = make_result("iocp", "I/O completion port (CreateIoCompletionPort)");

    constexpr ULONG_PTR kPostKey = 0x5051;   // arbitrary values that identify the source
    constexpr ULONG_PTR kFileKey = 0x4B58;
    constexpr DWORD kPostBytes = 123;
    constexpr std::size_t kTotal = 32 * 1024;
    constexpr std::size_t kHalf = kTotal / 2;

    UniqueHandle port(::CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 1));
    if (!port) {
        set_failed(result, "CreateIoCompletionPort (new port)", ::GetLastError());
        return result;
    }

    // 1. Posted packet round trip with GetQueuedCompletionStatusEx.
    if (!::PostQueuedCompletionStatus(port.get(), kPostBytes, kPostKey, nullptr)) {
        set_failed(result, "PostQueuedCompletionStatus", ::GetLastError());
        return result;
    }
    OVERLAPPED_ENTRY entries[4] = {};
    ULONG removed = 0;
    if (!::GetQueuedCompletionStatusEx(port.get(), entries, 4, &removed, kShortWaitMs, FALSE)) {
        set_failed(result, "GetQueuedCompletionStatusEx (posted packet)", ::GetLastError());
        return result;
    }
    if (removed != 1 || entries[0].lpCompletionKey != kPostKey ||
        entries[0].dwNumberOfBytesTransferred != kPostBytes || entries[0].lpOverlapped != nullptr) {
        set_failed_message(result, "posted completion packet came back with unexpected contents");
        return result;
    }
    result.facts.push_back(ProbeFact::flag("posted_packet_ok", true));

    // 2. Associate an overlapped temporary file with the port.
    DWORD error = 0;
    const std::wstring path = temp_file_path(L"iocp");
    UniqueHandle file = create_overlapped_temp_file(path, error);
    if (!file) {
        set_failed(result, "CreateFileW (temporary overlapped file)", error);
        return result;
    }
    if (::CreateIoCompletionPort(file.get(), port.get(), kFileKey, 0) != port.get()) {
        set_failed(result, "CreateIoCompletionPort (associate file)", ::GetLastError());
        return result;
    }

    // 3. One write. A completion packet is queued even if WriteFile finishes
    //    immediately, because FILE_SKIP_COMPLETION_PORT_ON_SUCCESS is not used.
    auto write_op = std::make_unique<AsyncOperation>();
    write_op->buffer.resize(kTotal);
    fill_pattern(write_op->buffer.data(), kTotal, 51);
    if (!::WriteFile(file.get(), write_op->buffer.data(), static_cast<DWORD>(kTotal), nullptr,
                     &write_op->overlapped)) {
        error = ::GetLastError();
        if (error != ERROR_IO_PENDING) {
            set_failed(result, "WriteFile (IOCP)", error);
            return result;
        }
    }
    DWORD bytes = 0;
    ULONG_PTR key = 0;
    OVERLAPPED* completed = nullptr;
    const BOOL dequeued =
        ::GetQueuedCompletionStatus(port.get(), &bytes, &key, &completed, kLongWaitMs);
    if (!dequeued && completed == nullptr) {
        // Nothing dequeued: the write may still be pending. Cancel, then wait (bounded).
        const DWORD wait_error = ::GetLastError();
        ::CancelIoEx(file.get(), &write_op->overlapped);
        if (!::GetQueuedCompletionStatus(port.get(), &bytes, &key, &completed, kLongWaitMs) &&
            completed == nullptr) {
            write_op.release();  // deliberate leak: still owned by Windows
        }
        set_failed(result, "GetQueuedCompletionStatus (write)", wait_error);
        return result;
    }
    if (!dequeued) {
        set_failed(result, "IOCP write completion", ::GetLastError());
        return result;
    }
    if (completed != &write_op->overlapped || key != kFileKey || bytes != kTotal) {
        set_failed_message(result, "write completion packet did not match the submitted operation");
        return result;
    }

    // 4. Two concurrent reads; dequeue both completions in whatever order they arrive.
    auto read_a = std::make_unique<AsyncOperation>();
    auto read_b = std::make_unique<AsyncOperation>();
    read_a->buffer.resize(kHalf);
    read_b->buffer.resize(kHalf);
    set_offset(read_a->overlapped, 0);
    set_offset(read_b->overlapped, kHalf);

    int started = 0;
    DWORD start_error = 0;
    for (AsyncOperation* operation : {read_a.get(), read_b.get()}) {
        if (!::ReadFile(file.get(), operation->buffer.data(), static_cast<DWORD>(kHalf), nullptr,
                        &operation->overlapped)) {
            const DWORD read_error = ::GetLastError();
            if (read_error != ERROR_IO_PENDING) {
                start_error = read_error;
                break;
            }
        }
        ++started;
    }

    bool a_done = started < 1;
    bool b_done = started < 2;
    bool data_error = false;
    DWORD completion_error = 0;
    const std::int64_t deadline = qpc_now() + qpc_frequency() * 10;  // 10 s bound
    bool cancel_requested = false;
    while ((!a_done || !b_done) && qpc_now() < deadline) {
        removed = 0;
        if (!::GetQueuedCompletionStatusEx(port.get(), entries, 4, &removed, kShortWaitMs, FALSE)) {
            const DWORD wait_error = ::GetLastError();
            if (wait_error == WAIT_TIMEOUT) {
                if (!cancel_requested) {
                    ::CancelIoEx(file.get(), nullptr);  // cancel everything still pending
                    cancel_requested = true;
                }
                continue;
            }
            completion_error = wait_error;
            break;
        }
        for (ULONG index = 0; index < removed; ++index) {
            const OVERLAPPED_ENTRY& entry = entries[index];
            // OVERLAPPED.Internal holds the operation's NTSTATUS; 0 means success.
            const bool ok = entry.lpOverlapped != nullptr && entry.lpOverlapped->Internal == 0 &&
                            entry.dwNumberOfBytesTransferred == kHalf &&
                            entry.lpCompletionKey == kFileKey;
            if (entry.lpOverlapped == &read_a->overlapped) {
                a_done = true;
                data_error = data_error || !ok;
            } else if (entry.lpOverlapped == &read_b->overlapped) {
                b_done = true;
                data_error = data_error || !ok;
            }
        }
    }
    result.facts.push_back(ProbeFact::i64("reads_in_flight", started));

    if (!a_done || !b_done) {
        // Completions never arrived: leave the memory to Windows (deliberate leak).
        if (!a_done) {
            read_a.release();
        }
        if (!b_done) {
            read_b.release();
        }
        set_failed_message(result, "read completions did not arrive within 10 seconds");
        return result;
    }
    if (started != 2) {
        set_failed(result, "ReadFile (IOCP)", start_error);
        return result;
    }
    if (completion_error != 0) {
        set_failed(result, "GetQueuedCompletionStatusEx (reads)", completion_error);
        return result;
    }
    if (data_error) {
        set_failed_message(result, "a read completion reported an error or a wrong byte count");
        return result;
    }

    std::vector<unsigned char> expected(kTotal);
    fill_pattern(expected.data(), kTotal, 51);
    if (std::memcmp(read_a->buffer.data(), expected.data(), kHalf) != 0 ||
        std::memcmp(read_b->buffer.data(), expected.data() + kHalf, kHalf) != 0) {
        set_failed_message(result, "data read through the IOCP differs from the data written");
        return result;
    }

    set_supported(result,
                  "posted packet, one write and two concurrent reads completed through the port "
                  "and matched to their OVERLAPPED structures");
    return result;
}

}  // namespace kernivex::telemetry
