// KERNIVEX - named pipe, shared memory, named event and named semaphore probes.
//
// All objects get unique names ("kernivex-probe-<pid>-<tick>-<n>") and live
// only inside this process for the duration of one probe.
#include "probe_internal.hpp"

#include "kernivex/core/handle.hpp"

#include <array>
#include <cstring>

namespace kernivex::telemetry {

using core::MappedView;
using core::UniqueHandle;
using namespace detail;

namespace {

// Writes all bytes to a synchronous (non-overlapped) handle.
bool write_all(HANDLE handle, const unsigned char* data, DWORD size, DWORD& error) {
    DWORD total = 0;
    while (total < size) {
        DWORD written = 0;
        if (!::WriteFile(handle, data + total, size - total, &written, nullptr)) {
            error = ::GetLastError();
            return false;
        }
        if (written == 0) {
            error = ERROR_WRITE_FAULT;
            return false;
        }
        total += written;
    }
    return true;
}

// Reads exactly `size` bytes from a synchronous handle, accepting partial reads.
bool read_exact(HANDLE handle, unsigned char* data, DWORD size, DWORD& error) {
    DWORD total = 0;
    while (total < size) {
        DWORD read = 0;
        if (!::ReadFile(handle, data + total, size - total, &read, nullptr)) {
            error = ::GetLastError();
            return false;
        }
        if (read == 0) {
            error = ERROR_HANDLE_EOF;
            return false;
        }
        total += read;
    }
    return true;
}

}  // namespace

// ---------------------------------------------------------------------------
// Named pipe: server + client in one process, data both ways, peer PID check,
// and the FILE_FLAG_FIRST_PIPE_INSTANCE protection that M04 will rely on.
// ---------------------------------------------------------------------------
ProbeResult probe_named_pipe() {
    ProbeResult result = make_result("named_pipe", "Named pipe (CreateNamedPipeW, local only)");

    const std::wstring name = L"\\\\.\\pipe\\kernivex-probe-" + unique_suffix();

    UniqueHandle server(::CreateNamedPipeW(
        name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1, 4096, 4096, 0, nullptr));
    if (!server) {
        set_failed(result, "CreateNamedPipeW", ::GetLastError());
        return result;
    }

    // A second instance with FILE_FLAG_FIRST_PIPE_INSTANCE must be refused.
    {
        UniqueHandle second(::CreateNamedPipeW(
            name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
            1, 4096, 4096, 0, nullptr));
        const DWORD second_error = second ? 0 : ::GetLastError();
        result.facts.push_back(ProbeFact::flag("second_instance_rejected", !second));
        result.facts.push_back(ProbeFact::u64("second_instance_error", second_error));
        if (second) {
            set_failed_message(result,
                               "a second pipe instance with the same name was allowed; "
                               "FILE_FLAG_FIRST_PIPE_INSTANCE protection did not work");
            return result;
        }
    }

    // Connect a client. The pipe instance already exists, so CreateFileW
    // connects immediately; ConnectNamedPipe then reports ERROR_PIPE_CONNECTED.
    UniqueHandle client(::CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                      OPEN_EXISTING, 0, nullptr));
    if (!client) {
        set_failed(result, "CreateFileW (pipe client)", ::GetLastError());
        return result;
    }
    if (!::ConnectNamedPipe(server.get(), nullptr)) {
        const DWORD error = ::GetLastError();
        if (error != ERROR_PIPE_CONNECTED) {
            set_failed(result, "ConnectNamedPipe", error);
            return result;
        }
    }

    // Peer validation (used by M04): the client process id must be ours.
    ULONG client_pid = 0;
    if (!::GetNamedPipeClientProcessId(server.get(), &client_pid)) {
        set_failed(result, "GetNamedPipeClientProcessId", ::GetLastError());
        return result;
    }
    result.facts.push_back(ProbeFact::u64("client_process_id", client_pid));
    if (client_pid != ::GetCurrentProcessId()) {
        set_failed_message(result, "GetNamedPipeClientProcessId returned an unexpected process id");
        return result;
    }

    // Data client -> server, then server -> client.
    std::array<unsigned char, 1024> sent{};
    std::array<unsigned char, 1024> received{};
    DWORD error = 0;
    fill_pattern(sent.data(), sent.size(), 11);
    if (!write_all(client.get(), sent.data(), static_cast<DWORD>(sent.size()), error)) {
        set_failed(result, "WriteFile (client to server)", error);
        return result;
    }
    if (!read_exact(server.get(), received.data(), static_cast<DWORD>(received.size()), error)) {
        set_failed(result, "ReadFile (server)", error);
        return result;
    }
    if (sent != received) {
        set_failed_message(result, "data read by the server differs from the data written");
        return result;
    }

    fill_pattern(sent.data(), sent.size(), 12);
    if (!write_all(server.get(), sent.data(), static_cast<DWORD>(sent.size()), error)) {
        set_failed(result, "WriteFile (server to client)", error);
        return result;
    }
    if (!read_exact(client.get(), received.data(), static_cast<DWORD>(received.size()), error)) {
        set_failed(result, "ReadFile (client)", error);
        return result;
    }
    if (sent != received) {
        set_failed_message(result, "data read by the client differs from the data written");
        return result;
    }
    result.facts.push_back(ProbeFact::u64("bytes_each_direction", sent.size()));

    ::DisconnectNamedPipe(server.get());
    set_supported(result,
                  "byte pipe connected, 1024 bytes verified each way, client PID validated, "
                  "second instance refused");
    return result;
}

// ---------------------------------------------------------------------------
// Shared memory: named page-file-backed mapping opened twice, two views,
// plain bytes and 64-bit Interlocked operations visible through both views.
// ---------------------------------------------------------------------------
ProbeResult probe_shared_memory() {
    ProbeResult result =
        make_result("shared_memory", "Shared memory (CreateFileMappingW / MapViewOfFile)");

    constexpr DWORD kSize = 64 * 1024;
    const std::wstring name = L"Local\\kernivex-probe-shm-" + unique_suffix();

    ::SetLastError(ERROR_SUCCESS);  // so ERROR_ALREADY_EXISTS below is not a stale value
    UniqueHandle mapping(::CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                              kSize, name.c_str()));
    if (!mapping) {
        set_failed(result, "CreateFileMappingW", ::GetLastError());
        return result;
    }
    if (::GetLastError() == ERROR_ALREADY_EXISTS) {
        set_failed_message(result, "a mapping with the unique probe name already existed");
        return result;
    }

    UniqueHandle opened(::OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, name.c_str()));
    if (!opened) {
        set_failed(result, "OpenFileMappingW", ::GetLastError());
        return result;
    }

    MappedView first(::MapViewOfFile(mapping.get(), FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, kSize));
    if (!first) {
        set_failed(result, "MapViewOfFile (first view)", ::GetLastError());
        return result;
    }
    MappedView second(::MapViewOfFile(opened.get(), FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, kSize));
    if (!second) {
        set_failed(result, "MapViewOfFile (second view)", ::GetLastError());
        return result;
    }
    result.facts.push_back(ProbeFact::flag("views_at_different_addresses", first.get() != second.get()));

    // Plain bytes written through view 1 must be visible through view 2.
    auto* bytes_first = static_cast<unsigned char*>(first.get());
    auto* bytes_second = static_cast<unsigned char*>(second.get());
    constexpr std::size_t kDataOffset = 4096;
    constexpr std::size_t kDataSize = 8192;
    fill_pattern(bytes_first + kDataOffset, kDataSize, 21);
    std::array<unsigned char, kDataSize> expected{};
    fill_pattern(expected.data(), expected.size(), 21);
    if (std::memcmp(bytes_second + kDataOffset, expected.data(), kDataSize) != 0) {
        set_failed_message(result, "bytes written through one view were not visible through the other");
        return result;
    }

    // Interlocked operations on an 8-byte aligned counter (views are 64 KiB aligned).
    auto* counter_first = reinterpret_cast<volatile LONG64*>(bytes_first);
    auto* counter_second = reinterpret_cast<volatile LONG64*>(bytes_second);
    constexpr LONG64 kMarker = 0x4B4E5658'00000001LL;
    ::InterlockedExchange64(counter_first, kMarker);
    const LONG64 seen = ::InterlockedCompareExchange64(counter_second, 0, 0);  // atomic read
    ::InterlockedIncrement64(counter_second);
    const LONG64 after = ::InterlockedCompareExchange64(counter_first, 0, 0);
    if (seen != kMarker || after != kMarker + 1) {
        set_failed_message(result, "Interlocked operations were not visible across views");
        return result;
    }
    result.facts.push_back(ProbeFact::u64("mapping_bytes", kSize));
    result.facts.push_back(ProbeFact::flag("interlocked_64bit_ok", true));

    set_supported(result,
                  "named mapping opened twice; bytes and Interlocked 64-bit operations "
                  "visible across two views");
    return result;
}

// ---------------------------------------------------------------------------
// Named auto-reset event opened by name, signalled through the second handle.
// ---------------------------------------------------------------------------
ProbeResult probe_named_event() {
    ProbeResult result = make_result("named_event", "Named synchronization event (CreateEventW)");

    const std::wstring name = L"Local\\kernivex-probe-event-" + unique_suffix();
    ::SetLastError(ERROR_SUCCESS);
    UniqueHandle event(::CreateEventW(nullptr, FALSE /*auto-reset*/, FALSE, name.c_str()));
    if (!event) {
        set_failed(result, "CreateEventW", ::GetLastError());
        return result;
    }
    if (::GetLastError() == ERROR_ALREADY_EXISTS) {
        set_failed_message(result, "an event with the unique probe name already existed");
        return result;
    }
    UniqueHandle opened(::OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, name.c_str()));
    if (!opened) {
        set_failed(result, "OpenEventW", ::GetLastError());
        return result;
    }

    if (::WaitForSingleObject(event.get(), 0) != WAIT_TIMEOUT) {
        set_failed_message(result, "a new event was unexpectedly signalled");
        return result;
    }
    if (!::SetEvent(opened.get())) {
        set_failed(result, "SetEvent", ::GetLastError());
        return result;
    }
    const DWORD first_wait = ::WaitForSingleObject(event.get(), kShortWaitMs);
    if (first_wait != WAIT_OBJECT_0) {
        set_failed(result, "WaitForSingleObject after SetEvent",
                   first_wait == WAIT_FAILED ? ::GetLastError() : first_wait);
        return result;
    }
    // Auto-reset: the successful wait consumed the signal.
    const bool auto_reset_ok = ::WaitForSingleObject(event.get(), 0) == WAIT_TIMEOUT;
    result.facts.push_back(ProbeFact::flag("auto_reset_ok", auto_reset_ok));
    if (!auto_reset_ok) {
        set_failed_message(result, "auto-reset event stayed signalled after a successful wait");
        return result;
    }

    set_supported(result, "named auto-reset event signalled through a second handle and reset correctly");
    return result;
}

// ---------------------------------------------------------------------------
// Named semaphore with maximum count 4: release 2, consume 2, over-release refused.
// ---------------------------------------------------------------------------
ProbeResult probe_named_semaphore() {
    ProbeResult result =
        make_result("named_semaphore", "Named semaphore (CreateSemaphoreW)");

    const std::wstring name = L"Local\\kernivex-probe-sem-" + unique_suffix();
    ::SetLastError(ERROR_SUCCESS);
    UniqueHandle semaphore(::CreateSemaphoreW(nullptr, 0, 4, name.c_str()));
    if (!semaphore) {
        set_failed(result, "CreateSemaphoreW", ::GetLastError());
        return result;
    }
    if (::GetLastError() == ERROR_ALREADY_EXISTS) {
        set_failed_message(result, "a semaphore with the unique probe name already existed");
        return result;
    }
    UniqueHandle opened(::OpenSemaphoreW(SEMAPHORE_MODIFY_STATE | SYNCHRONIZE, FALSE, name.c_str()));
    if (!opened) {
        set_failed(result, "OpenSemaphoreW", ::GetLastError());
        return result;
    }

    LONG previous = -1;
    if (!::ReleaseSemaphore(opened.get(), 2, &previous)) {
        set_failed(result, "ReleaseSemaphore", ::GetLastError());
        return result;
    }
    if (previous != 0) {
        set_failed_message(result, "semaphore previous count was not 0");
        return result;
    }
    const bool first = ::WaitForSingleObject(semaphore.get(), kShortWaitMs) == WAIT_OBJECT_0;
    const bool second = ::WaitForSingleObject(semaphore.get(), kShortWaitMs) == WAIT_OBJECT_0;
    const bool third_empty = ::WaitForSingleObject(semaphore.get(), 0) == WAIT_TIMEOUT;
    if (!first || !second || !third_empty) {
        set_failed_message(result, "semaphore count did not behave as released (2 waits then empty)");
        return result;
    }

    // Releasing beyond the maximum (4) must fail with ERROR_TOO_MANY_POSTS.
    const BOOL over = ::ReleaseSemaphore(opened.get(), 5, nullptr);
    const DWORD over_error = over ? 0 : ::GetLastError();
    result.facts.push_back(ProbeFact::flag("over_release_refused", !over));
    result.facts.push_back(ProbeFact::u64("over_release_error", over_error));
    if (over) {
        set_failed_message(result, "releasing beyond the maximum count was allowed");
        return result;
    }

    set_supported(result, "named semaphore released and consumed through two handles; limit enforced");
    return result;
}

}  // namespace kernivex::telemetry
