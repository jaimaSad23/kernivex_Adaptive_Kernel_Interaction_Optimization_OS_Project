// =============================================================================
// KERNIVEX - standalone Windows capability probe (single source file)
//
// Purpose: prove, on THIS computer, that the Windows features KERNIVEX will
// rely on actually work, before anything is designed around them.
//
// Every check really calls the API and verifies the result. Each check ends as:
//   SUPPORTED   - exercised and behaved as documented
//   UNSUPPORTED - could not be made to work here (API missing, returned an
//                 error, or produced wrong results); the Windows error code is shown
//   UNVERIFIED  - not determined by this probe (e.g. not compiled, or would
//                 need elevation, which this probe never requests)
//
// Required checks (all must be SUPPORTED for exit code 0):
//   process_creation      CreateProcessW child runs and returns exit code 42
//   named_pipe            parent <-> CHILD PROCESS exchange over a local named pipe
//   loopback_socket       Winsock TCP exchange over 127.0.0.1
//   shared_memory_event   named mapping shared with a CHILD PROCESS, coordinated
//                         by named events
//   interlocked           aligned 64-bit Interlocked increments by BOTH processes
//                         at the same time on one shared counter, no lost updates
//   qpc                   QueryPerformanceCounter frequency and monotonicity
//   waitable_timer        high-resolution waitable timer (with fallback)
//   iocp_overlapped       real overlapped file I/O completed through an IOCP,
//                         plus a cancelled operation completing through the IOCP
// Optional checks (never change the exit code):
//   ioring                Windows I/O Ring: compiled only if ioringapi.h exists,
//                         functions resolved at run time with GetProcAddress
//   etw_permissions       whether this account could control ETW sessions
//                         (read-only token check; no session is started)
//
// Exit codes: 0 all required checks SUPPORTED, 5 at least one is not, 2 bad arguments.
// Internal: "capability_probe.exe --child <role> ..." is used by the probe itself.
// =============================================================================

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#if defined(_M_ARM64EC) || !(defined(_M_X64) || defined(__x86_64__))
#error "Build the capability probe for x64."
#endif

#if defined(__has_include)
#if __has_include(<ioringapi.h>)
#include <ioringapi.h>
#define KX_HAS_IORING_HEADER 1
#endif
#endif
#if defined(KX_HAS_IORING_HEADER) && defined(NTDDI_WIN10_CO) && (NTDDI_VERSION >= NTDDI_WIN10_CO)
#define KX_IORING_COMPILED 1
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#ifndef KX_SDK_VERSION
#define KX_SDK_VERSION "unknown"
#endif
#ifndef KX_COMPILER_VERSION
#define KX_COMPILER_VERSION "unknown"
#endif
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace {

// ---------------------------------------------------------------------------
// Constants
// ---------------------------------------------------------------------------
constexpr int kExitAllRequiredSupported = 0;
constexpr int kExitUsage = 2;
constexpr int kExitRequiredMissing = 5;
constexpr int kChildExitCodeForProcessCheck = 42;
constexpr DWORD kWaitMs = 10000;       // bound for every cross-process wait
constexpr DWORD kShortWaitMs = 2000;
constexpr std::uint32_t kPipeBytes = 4096;
constexpr LONG64 kIncrementsPerProcess = 1000000;
constexpr DWORD kSharedSize = 64 * 1024;
constexpr std::size_t kCounterOffset = 64;      // 64-byte aligned
constexpr std::size_t kChildFlagOffset = 128;   // 64-byte aligned
constexpr std::size_t kPatternOffset = 4096;
constexpr std::size_t kPatternSize = 8192;
constexpr std::uint32_t kSharedMagic = 0x5250584Bu;  // bytes "KXPR"

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
std::string narrow(const std::wstring& wide) {
    if (wide.empty()) {
        return {};
    }
    const int needed = ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                                             nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string text(static_cast<std::size_t>(needed), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), text.data(),
                          needed, nullptr, nullptr);
    return text;
}

std::string error_text(DWORD code) {
    wchar_t* buffer = nullptr;
    const DWORD length = ::FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, 0, reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    if (length == 0 || buffer == nullptr) {
        return "no system message";
    }
    std::wstring message(buffer, length);
    ::LocalFree(buffer);
    while (!message.empty() && (message.back() == L'\r' || message.back() == L'\n' || message.back() == L' ')) {
        message.pop_back();
    }
    return narrow(message);
}

std::int64_t qpc_now() {
    LARGE_INTEGER value{};
    ::QueryPerformanceCounter(&value);
    return value.QuadPart;
}

std::int64_t qpc_frequency() {
    LARGE_INTEGER value{};
    ::QueryPerformanceFrequency(&value);
    return value.QuadPart > 0 ? value.QuadPart : 1;
}

double elapsed_ms(std::int64_t start) {
    return static_cast<double>(qpc_now() - start) * 1000.0 / static_cast<double>(qpc_frequency());
}

std::wstring unique_suffix() {
    static std::atomic<unsigned> counter{0};
    return std::to_wstring(::GetCurrentProcessId()) + L"-" + std::to_wstring(qpc_now()) + L"-" +
           std::to_wstring(++counter);
}

void fill_pattern(unsigned char* data, std::size_t size, std::uint32_t seed) {
    std::uint32_t state = seed * 2654435761u + 0x9E3779B9u;
    if (state == 0) {
        state = 1;
    }
    for (std::size_t index = 0; index < size; ++index) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        data[index] = static_cast<unsigned char>(state & 0xFFu);
    }
}

std::string hex32(unsigned long value) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "0x%08lX", value);
    return buffer;
}

// Owns a HANDLE (CloseHandle). Treats nullptr and INVALID_HANDLE_VALUE as empty.
class Handle {
public:
    Handle() noexcept = default;
    explicit Handle(HANDLE handle) noexcept : handle_(handle) {}
    ~Handle() { reset(); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}
    Handle& operator=(Handle&& other) noexcept {
        if (this != &other) {
            reset(std::exchange(other.handle_, nullptr));
        }
        return *this;
    }
    [[nodiscard]] HANDLE get() const noexcept { return handle_; }
    [[nodiscard]] bool valid() const noexcept { return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE; }
    HANDLE release() noexcept { return std::exchange(handle_, nullptr); }
    void reset(HANDLE handle = nullptr) noexcept {
        if (valid()) {
            ::CloseHandle(handle_);
        }
        handle_ = handle;
    }

private:
    HANDLE handle_ = nullptr;
};

// Owns a mapped view (UnmapViewOfFile).
class View {
public:
    explicit View(void* address) noexcept : address_(address) {}
    ~View() {
        if (address_ != nullptr) {
            ::UnmapViewOfFile(address_);
        }
    }
    View(const View&) = delete;
    View& operator=(const View&) = delete;
    [[nodiscard]] unsigned char* bytes() const noexcept { return static_cast<unsigned char*>(address_); }
    [[nodiscard]] bool valid() const noexcept { return address_ != nullptr; }

private:
    void* address_ = nullptr;
};

// Owns a SOCKET (closesocket).
class Socket {
public:
    explicit Socket(SOCKET socket = INVALID_SOCKET) noexcept : socket_(socket) {}
    ~Socket() { reset(); }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    [[nodiscard]] SOCKET get() const noexcept { return socket_; }
    [[nodiscard]] bool valid() const noexcept { return socket_ != INVALID_SOCKET; }
    void reset(SOCKET socket = INVALID_SOCKET) noexcept {
        if (socket_ != INVALID_SOCKET) {
            ::closesocket(socket_);
        }
        socket_ = socket;
    }

private:
    SOCKET socket_ = INVALID_SOCKET;
};

// ---------------------------------------------------------------------------
// Result reporting
// ---------------------------------------------------------------------------
enum class Status { Supported, Unsupported, Unverified };

const char* status_label(Status status) {
    switch (status) {
        case Status::Supported: return "SUPPORTED  ";
        case Status::Unsupported: return "UNSUPPORTED";
        case Status::Unverified: return "UNVERIFIED ";
    }
    return "UNVERIFIED ";
}

struct Check {
    std::string id;
    bool required = true;
    Status status = Status::Unverified;
    std::string detail = "check did not finish";
    DWORD windows_error = 0;
    long hresult = 0;
    double ms = 0.0;
    std::vector<std::string> facts;

    void fact(const std::string& key, const std::string& value) { facts.push_back(key + " = " + value); }
    void fact(const std::string& key, long long value) { fact(key, std::to_string(value)); }
    void fact_bool(const std::string& key, bool value) { fact(key, std::string(value ? "true" : "false")); }
    void fact_double(const std::string& key, double value) {
        char buffer[64];
        std::snprintf(buffer, sizeof(buffer), "%.3f", value);
        fact(key, std::string(buffer));
    }

    void supported(std::string text) {
        status = Status::Supported;
        detail = std::move(text);
    }
    void unsupported(std::string text, DWORD error = 0) {
        status = Status::Unsupported;
        windows_error = error;
        detail = std::move(text);
        if (error != 0) {
            detail += " [Windows error " + std::to_string(error) + ": " + error_text(error) + "]";
        }
    }
    void unverified(std::string text) {
        status = Status::Unverified;
        detail = std::move(text);
    }
};

Check make_check(const char* id, bool required = true) {
    Check check;
    check.id = id;
    check.required = required;
    return check;
}

// ---------------------------------------------------------------------------
// Child-process support
// ---------------------------------------------------------------------------
std::wstring own_executable_path() {
    std::vector<wchar_t> path(MAX_PATH);
    for (;;) {
        const DWORD length = ::GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0) {
            return {};
        }
        if (length < path.size()) {
            return std::wstring(path.data(), length);
        }
        if (path.size() >= 32768) {
            return {};
        }
        path.resize(path.size() * 2);
    }
}

struct Child {
    Handle process;
    Handle thread;
    DWORD process_id = 0;
};

// Starts "<this exe> --child <arguments>". Returns false and sets `error` on failure.
bool start_child(const std::wstring& arguments, Child& child, DWORD& error) {
    const std::wstring executable = own_executable_path();
    if (executable.empty()) {
        error = ::GetLastError();
        return false;
    }
    std::wstring command = L"\"" + executable + L"\" --child " + arguments;
    std::vector<wchar_t> buffer(command.begin(), command.end());
    buffer.push_back(L'\0');
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info{};
    if (!::CreateProcessW(executable.c_str(), buffer.data(), nullptr, nullptr, FALSE,
                          CREATE_NO_WINDOW, nullptr, nullptr, &startup, &info)) {
        error = ::GetLastError();
        return false;
    }
    child.process.reset(info.hProcess);
    child.thread.reset(info.hThread);
    child.process_id = info.dwProcessId;
    return true;
}

// Waits (bounded) for our own child to exit; terminates it on timeout.
// Returns true and the exit code if it exited by itself.
bool finish_child(Child& child, DWORD timeout_ms, DWORD& exit_code) {
    if (!child.process.valid()) {
        return false;
    }
    if (::WaitForSingleObject(child.process.get(), timeout_ms) != WAIT_OBJECT_0) {
        ::TerminateProcess(child.process.get(), 1);  // only ever our own child
        ::WaitForSingleObject(child.process.get(), kShortWaitMs);
        return false;
    }
    return ::GetExitCodeProcess(child.process.get(), &exit_code) != FALSE;
}

// ---------------------------------------------------------------------------
// Overlapped helper (event based). If an operation does not finish within the
// timeout it is cancelled; if it STILL does not finish, the caller must leak
// the OVERLAPPED and buffer instead of freeing memory Windows may write into.
// ---------------------------------------------------------------------------
struct Operation {
    OVERLAPPED overlapped{};
    Handle event;
    std::vector<unsigned char> buffer;
};

enum class Wait { Done, Error, StillPending };

Wait wait_operation(HANDLE handle, Operation& operation, DWORD timeout_ms, DWORD& bytes, DWORD& error) {
    bytes = 0;
    error = 0;
    if (::GetOverlappedResultEx(handle, &operation.overlapped, &bytes, timeout_ms, FALSE)) {
        return Wait::Done;
    }
    error = ::GetLastError();
    if (error != WAIT_TIMEOUT && error != ERROR_IO_INCOMPLETE) {
        return Wait::Error;
    }
    ::CancelIoEx(handle, &operation.overlapped);
    DWORD ignored = 0;
    if (!::GetOverlappedResultEx(handle, &operation.overlapped, &ignored, kShortWaitMs, FALSE)) {
        const DWORD after = ::GetLastError();
        if (after == WAIT_TIMEOUT || after == ERROR_IO_INCOMPLETE) {
            return Wait::StillPending;
        }
    }
    return Wait::Error;  // finished only because of cancellation; `error` keeps the timeout code
}

std::unique_ptr<Operation> new_operation(std::size_t size, DWORD& error) {
    auto operation = std::make_unique<Operation>();
    operation->buffer.resize(size);
    operation->event.reset(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!operation->event.valid()) {
        error = ::GetLastError();
        return nullptr;
    }
    operation->overlapped.hEvent = operation->event.get();
    return operation;
}

// ===========================================================================
// CHILD ROLES (run inside the child process)
// ===========================================================================

// Child exit codes: 0 = success; 10..19 pipe role; 20..29 shared-memory role.
int child_pipe_echo(const wchar_t* pipe_name) {
    if (!::WaitNamedPipeW(pipe_name, 5000)) {
        return 10;
    }
    Handle pipe(::CreateFileW(pipe_name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr));
    if (!pipe.valid()) {
        return 11;
    }
    std::vector<unsigned char> data(kPipeBytes);
    DWORD total = 0;
    while (total < kPipeBytes) {
        DWORD read = 0;
        if (!::ReadFile(pipe.get(), data.data() + total, kPipeBytes - total, &read, nullptr) || read == 0) {
            return 12;
        }
        total += read;
    }
    total = 0;
    while (total < kPipeBytes) {
        DWORD written = 0;
        if (!::WriteFile(pipe.get(), data.data() + total, kPipeBytes - total, &written, nullptr) || written == 0) {
            return 13;
        }
        total += written;
    }
    ::FlushFileBuffers(pipe.get());  // wait until the parent has read everything
    return 0;
}

int child_shared_memory(const wchar_t* map_name, const wchar_t* ready_name, const wchar_t* start_name,
                        const wchar_t* done_name, const wchar_t* iterations_text) {
    const LONG64 iterations = static_cast<LONG64>(std::wcstoll(iterations_text, nullptr, 10));
    if (iterations <= 0) {
        return 20;
    }
    Handle mapping(::OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, map_name));
    if (!mapping.valid()) {
        return 21;
    }
    View view(::MapViewOfFile(mapping.get(), FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, kSharedSize));
    if (!view.valid()) {
        return 22;
    }
    Handle ready(::OpenEventW(EVENT_MODIFY_STATE, FALSE, ready_name));
    Handle start(::OpenEventW(SYNCHRONIZE, FALSE, start_name));
    Handle done(::OpenEventW(EVENT_MODIFY_STATE, FALSE, done_name));
    if (!ready.valid() || !start.valid() || !done.valid()) {
        return 23;
    }
    std::uint32_t magic = 0;
    std::memcpy(&magic, view.bytes(), sizeof(magic));
    if (magic != kSharedMagic) {
        return 24;  // the parent's header is not visible here
    }
    // Tell the parent we are ready, then wait for the common start signal so
    // both processes increment the shared counter at the same time.
    if (!::SetEvent(ready.get())) {
        return 27;
    }
    if (::WaitForSingleObject(start.get(), kWaitMs) != WAIT_OBJECT_0) {
        return 25;
    }
    auto* counter = reinterpret_cast<volatile LONG64*>(view.bytes() + kCounterOffset);
    for (LONG64 index = 0; index < iterations; ++index) {
        ::InterlockedIncrement64(counter);
    }
    fill_pattern(view.bytes() + kPatternOffset, kPatternSize, 77);
    // Publish "child finished writing" with a full-barrier Interlocked store, then signal.
    ::InterlockedExchange(reinterpret_cast<volatile LONG*>(view.bytes() + kChildFlagOffset), 1);
    if (!::SetEvent(done.get())) {
        return 26;
    }
    return 0;
}

int run_child(int argc, wchar_t** argv) {
    // argv: [0]=exe [1]=--child [2]=role ...
    const std::wstring role = argv[2];
    if (role == L"exit42" && argc == 3) {
        return kChildExitCodeForProcessCheck;
    }
    if (role == L"pipe-echo" && argc == 4) {
        return child_pipe_echo(argv[3]);
    }
    if (role == L"shm" && argc == 8) {
        return child_shared_memory(argv[3], argv[4], argv[5], argv[6], argv[7]);
    }
    return kExitUsage;
}

// ===========================================================================
// CHECKS (run in the parent process)
// ===========================================================================

Check check_process_creation() {
    Check check = make_check("process_creation");
    Child child;
    DWORD error = 0;
    if (!start_child(L"exit42", child, error)) {
        check.unsupported("CreateProcessW failed", error);
        return check;
    }
    check.fact("child_process_id", static_cast<long long>(child.process_id));
    DWORD exit_code = 0;
    if (!finish_child(child, kWaitMs, exit_code)) {
        check.unsupported("child did not exit within 10 s (terminated)", WAIT_TIMEOUT);
        return check;
    }
    check.fact("child_exit_code", static_cast<long long>(exit_code));
    if (exit_code != kChildExitCodeForProcessCheck) {
        check.unsupported("child exited with code " + std::to_string(exit_code) + ", expected 42");
        return check;
    }
    check.supported("CreateProcessW started a child that ran and returned exit code 42");
    return check;
}

Check check_named_pipe() {
    Check check = make_check("named_pipe");
    const std::wstring name = L"\\\\.\\pipe\\kernivex-probe-" + unique_suffix();
    Handle pipe(::CreateNamedPipeW(
        name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 8192, 8192, 0, nullptr));
    if (!pipe.valid()) {
        check.unsupported("CreateNamedPipeW failed", ::GetLastError());
        return check;
    }

    DWORD error = 0;
    auto connect = new_operation(0, error);
    if (!connect) {
        check.unsupported("CreateEventW failed", error);
        return check;
    }
    bool connected_now = false;
    if (!::ConnectNamedPipe(pipe.get(), &connect->overlapped)) {
        error = ::GetLastError();
        if (error == ERROR_PIPE_CONNECTED) {
            connected_now = true;
        } else if (error != ERROR_IO_PENDING) {
            check.unsupported("ConnectNamedPipe failed", error);
            return check;
        }
    }

    Child child;
    if (!start_child(L"pipe-echo \"" + name + L"\"", child, error)) {
        if (!connected_now) {
            DWORD bytes = 0;
            if (wait_operation(pipe.get(), *connect, 0, bytes, error) == Wait::StillPending) {
                connect.release();  // deliberate leak: still owned by Windows
            }
        }
        check.unsupported("CreateProcessW (pipe child) failed", error);
        return check;
    }

    DWORD bytes = 0;
    if (!connected_now) {
        const Wait waited = wait_operation(pipe.get(), *connect, kWaitMs, bytes, error);
        if (waited != Wait::Done) {
            if (waited == Wait::StillPending) {
                connect.release();
            }
            DWORD ignored = 0;
            finish_child(child, 0, ignored);
            check.unsupported("child did not connect to the pipe", error);
            return check;
        }
    }

    ULONG client_pid = 0;
    if (!::GetNamedPipeClientProcessId(pipe.get(), &client_pid)) {
        check.unsupported("GetNamedPipeClientProcessId failed", ::GetLastError());
        DWORD ignored = 0;
        finish_child(child, 0, ignored);
        return check;
    }
    check.fact("child_process_id", static_cast<long long>(child.process_id));
    check.fact("pipe_client_process_id", static_cast<long long>(client_pid));

    // Parent -> child.
    auto write = new_operation(kPipeBytes, error);
    auto read = new_operation(kPipeBytes, error);
    if (!write || !read) {
        check.unsupported("CreateEventW failed", error);
        DWORD ignored = 0;
        finish_child(child, 0, ignored);
        return check;
    }
    fill_pattern(write->buffer.data(), kPipeBytes, 5);
    if (!::WriteFile(pipe.get(), write->buffer.data(), kPipeBytes, nullptr, &write->overlapped) &&
        ::GetLastError() != ERROR_IO_PENDING) {
        check.unsupported("WriteFile (overlapped, to child) failed", ::GetLastError());
        DWORD ignored = 0;
        finish_child(child, 0, ignored);
        return check;
    }
    Wait waited = wait_operation(pipe.get(), *write, kWaitMs, bytes, error);
    if (waited != Wait::Done || bytes != kPipeBytes) {
        if (waited == Wait::StillPending) {
            write.release();
        }
        DWORD ignored = 0;
        finish_child(child, 0, ignored);
        check.unsupported("overlapped write to the child did not complete", error);
        return check;
    }

    // Child -> parent (echo). Accept partial reads.
    DWORD total = 0;
    while (total < kPipeBytes) {
        ::ResetEvent(read->event.get());
        read->overlapped.Internal = 0;
        read->overlapped.InternalHigh = 0;
        if (!::ReadFile(pipe.get(), read->buffer.data() + total, kPipeBytes - total, nullptr, &read->overlapped) &&
            ::GetLastError() != ERROR_IO_PENDING) {
            error = ::GetLastError();
            break;
        }
        waited = wait_operation(pipe.get(), *read, kWaitMs, bytes, error);
        if (waited == Wait::StillPending) {
            read.release();
            break;
        }
        if (waited != Wait::Done || bytes == 0) {
            break;
        }
        total += bytes;
    }
    if (!read || total != kPipeBytes) {
        DWORD ignored = 0;
        finish_child(child, 0, ignored);
        check.unsupported("reading the echo from the child did not complete (" + std::to_string(total) +
                              " of " + std::to_string(kPipeBytes) + " bytes)",
                          error);
        return check;
    }
    const bool same = std::memcmp(read->buffer.data(), write->buffer.data(), kPipeBytes) == 0;

    DWORD exit_code = 0;
    const bool exited = finish_child(child, kWaitMs, exit_code);
    check.fact("child_exit_code", exited ? static_cast<long long>(exit_code) : -1);
    check.fact("bytes_each_direction", static_cast<long long>(kPipeBytes));
    if (!same) {
        check.unsupported("data echoed by the child differs from the data sent");
        return check;
    }
    if (client_pid != child.process_id) {
        check.unsupported("pipe client process id does not match the child process id");
        return check;
    }
    if (!exited || exit_code != 0) {
        check.unsupported("pipe child reported failure (exit code " + std::to_string(exit_code) + ")");
        return check;
    }
    check.supported("4096 bytes sent to a child process and echoed back over a local named pipe; "
                    "client PID matches the child");
    return check;
}

Check check_loopback_socket() {
    Check check = make_check("loopback_socket");
    WSADATA wsa{};
    const int started = ::WSAStartup(MAKEWORD(2, 2), &wsa);
    if (started != 0) {
        check.unsupported("WSAStartup failed", static_cast<DWORD>(started));
        return check;
    }
    struct Cleanup {
        ~Cleanup() { ::WSACleanup(); }
    } cleanup;

    auto fail = [&check](const char* what) {
        check.unsupported(what, static_cast<DWORD>(::WSAGetLastError()));
        return check;
    };

    Socket listener(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (!listener.valid()) {
        return fail("socket (listener) failed");
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = 0;
    address.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
    if (::bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        return fail("bind to 127.0.0.1:0 failed");
    }
    if (::listen(listener.get(), 1) != 0) {
        return fail("listen failed");
    }
    sockaddr_in bound{};
    int bound_length = sizeof(bound);
    if (::getsockname(listener.get(), reinterpret_cast<sockaddr*>(&bound), &bound_length) != 0) {
        return fail("getsockname failed");
    }
    check.fact("ephemeral_port", static_cast<long long>(::ntohs(bound.sin_port)));

    Socket client(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (!client.valid()) {
        return fail("socket (client) failed");
    }
    const DWORD timeout = 5000;
    ::setsockopt(client.get(), SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    ::setsockopt(client.get(), SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    if (::connect(client.get(), reinterpret_cast<const sockaddr*>(&bound), sizeof(bound)) != 0) {
        return fail("connect to 127.0.0.1 failed");
    }
    const BOOL no_delay = TRUE;
    if (::setsockopt(client.get(), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&no_delay),
                     sizeof(no_delay)) != 0) {
        return fail("setsockopt TCP_NODELAY failed");
    }

    WSAPOLLFD poll_entry{};
    poll_entry.fd = listener.get();
    poll_entry.events = POLLRDNORM;
    const int ready = ::WSAPoll(&poll_entry, 1, 5000);
    if (ready == SOCKET_ERROR) {
        return fail("WSAPoll failed");
    }
    if (ready == 0) {
        check.unsupported("no connection to accept within 5 s", WAIT_TIMEOUT);
        return check;
    }
    sockaddr_in peer{};
    int peer_length = sizeof(peer);
    Socket server(::accept(listener.get(), reinterpret_cast<sockaddr*>(&peer), &peer_length));
    if (!server.valid()) {
        return fail("accept failed");
    }
    listener.reset();
    ::setsockopt(server.get(), SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    ::setsockopt(server.get(), SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    check.fact_bool("peer_is_127.0.0.1", peer.sin_addr.s_addr == ::htonl(INADDR_LOOPBACK));

    std::array<unsigned char, 4096> sent{};
    std::array<unsigned char, 4096> received{};
    for (int round = 0; round < 2; ++round) {
        SOCKET from = round == 0 ? client.get() : server.get();
        SOCKET to = round == 0 ? server.get() : client.get();
        fill_pattern(sent.data(), sent.size(), static_cast<std::uint32_t>(90 + round));
        int total = 0;
        while (total < static_cast<int>(sent.size())) {
            const int n = ::send(from, reinterpret_cast<const char*>(sent.data()) + total,
                                 static_cast<int>(sent.size()) - total, 0);
            if (n == SOCKET_ERROR) {
                return fail("send failed");
            }
            total += n;
        }
        total = 0;
        while (total < static_cast<int>(received.size())) {
            const int n = ::recv(to, reinterpret_cast<char*>(received.data()) + total,
                                 static_cast<int>(received.size()) - total, 0);
            if (n == SOCKET_ERROR) {
                return fail("recv failed");
            }
            if (n == 0) {
                check.unsupported("peer closed the connection early");
                return check;
            }
            total += n;
        }
        if (sent != received) {
            check.unsupported("data received differs from data sent");
            return check;
        }
    }
    if (peer.sin_addr.s_addr != ::htonl(INADDR_LOOPBACK)) {
        check.unsupported("accepted peer is not 127.0.0.1");
        return check;
    }
    check.fact("winsock_version", std::to_string(LOBYTE(wsa.wVersion)) + "." + std::to_string(HIBYTE(wsa.wVersion)));
    check.supported("TCP over 127.0.0.1: 4096 bytes verified in each direction, TCP_NODELAY set");
    return check;
}

// Runs one cross-process session and fills TWO checks: shared memory + event, and Interlocked.
void check_shared_memory_and_interlocked(Check& shm, Check& atomic) {
    shm = make_check("shared_memory_event");
    atomic = make_check("interlocked");

    const std::wstring suffix = unique_suffix();
    const std::wstring map_name = L"Local\\kernivex-probe-map-" + suffix;
    const std::wstring ready_name = L"Local\\kernivex-probe-ready-" + suffix;
    const std::wstring start_name = L"Local\\kernivex-probe-start-" + suffix;
    const std::wstring done_name = L"Local\\kernivex-probe-done-" + suffix;

    SYSTEM_INFO system{};
    ::GetSystemInfo(&system);
    shm.fact("allocation_granularity", static_cast<long long>(system.dwAllocationGranularity));

    ::SetLastError(ERROR_SUCCESS);
    Handle mapping(::CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, kSharedSize, map_name.c_str()));
    if (!mapping.valid() || ::GetLastError() == ERROR_ALREADY_EXISTS) {
        shm.unsupported("CreateFileMappingW failed or the unique name already existed", ::GetLastError());
        atomic.unverified("not run because shared memory was unavailable");
        return;
    }
    View view(::MapViewOfFile(mapping.get(), FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, kSharedSize));
    if (!view.valid()) {
        shm.unsupported("MapViewOfFile failed", ::GetLastError());
        atomic.unverified("not run because shared memory was unavailable");
        return;
    }
    Handle ready(::CreateEventW(nullptr, FALSE /*auto*/, FALSE, ready_name.c_str()));
    Handle start(::CreateEventW(nullptr, TRUE /*manual*/, FALSE, start_name.c_str()));
    Handle done(::CreateEventW(nullptr, FALSE /*auto*/, FALSE, done_name.c_str()));
    if (!ready.valid() || !start.valid() || !done.valid()) {
        shm.unsupported("CreateEventW (named) failed", ::GetLastError());
        atomic.unverified("not run because events were unavailable");
        return;
    }

    std::memcpy(view.bytes(), &kSharedMagic, sizeof(kSharedMagic));
    auto* counter = reinterpret_cast<volatile LONG64*>(view.bytes() + kCounterOffset);
    const auto counter_address = reinterpret_cast<std::uintptr_t>(counter);
    atomic.fact("counter_alignment_8", static_cast<long long>(counter_address % 8));
    atomic.fact("counter_alignment_64", static_cast<long long>(counter_address % 64));
    atomic.fact("view_alignment_to_granularity",
                static_cast<long long>(reinterpret_cast<std::uintptr_t>(view.bytes()) % system.dwAllocationGranularity));
    if (counter_address % 8 != 0) {
        atomic.unsupported("shared counter is not 8-byte aligned");
    }
    ::InterlockedExchange64(counter, 0);

    Child child;
    DWORD error = 0;
    const std::wstring arguments = L"shm \"" + map_name + L"\" \"" + ready_name + L"\" \"" + start_name +
                                   L"\" \"" + done_name + L"\" " + std::to_wstring(kIncrementsPerProcess);
    if (!start_child(arguments, child, error)) {
        shm.unsupported("CreateProcessW (shared-memory child) failed", error);
        atomic.unverified("not run because the child process could not start");
        return;
    }

    // Wait until the child is ready, then release both processes together.
    HANDLE ready_waits[2] = {ready.get(), child.process.get()};
    const DWORD ready_wait = ::WaitForMultipleObjects(2, ready_waits, FALSE, kWaitMs);
    if (ready_wait != WAIT_OBJECT_0) {
        DWORD early_exit = 0;
        const bool child_exited = finish_child(child, ready_wait == WAIT_OBJECT_0 + 1 ? kShortWaitMs : 0, early_exit);
        shm.fact("child_exit_code", child_exited ? static_cast<long long>(early_exit) : -1);
        shm.unsupported(ready_wait == WAIT_OBJECT_0 + 1
                            ? "child exited before opening the mapping and events (exit code " +
                                  std::to_string(early_exit) + ")"
                            : "child did not become ready within 10 s",
                        ready_wait == WAIT_FAILED ? ::GetLastError() : 0);
        atomic.unverified("not determined because the child did not start correctly");
        return;
    }
    const std::int64_t started = qpc_now();
    ::SetEvent(start.get());
    for (LONG64 index = 0; index < kIncrementsPerProcess; ++index) {
        ::InterlockedIncrement64(counter);
    }
    HANDLE waits[2] = {done.get(), child.process.get()};
    const DWORD waited = ::WaitForMultipleObjects(2, waits, FALSE, kWaitMs);
    const double busy_ms = elapsed_ms(started);
    DWORD exit_code = 0;
    const bool exited = finish_child(child, kWaitMs, exit_code);
    shm.fact("child_exit_code", exited ? static_cast<long long>(exit_code) : -1);

    if (waited != WAIT_OBJECT_0) {
        const std::string why = waited == WAIT_OBJECT_0 + 1
                                    ? "child exited before signalling (exit code " + std::to_string(exit_code) + ")"
                                    : "child did not signal the done event within 10 s";
        shm.unsupported(why, waited == WAIT_FAILED ? ::GetLastError() : 0);
        atomic.unverified("not determined because the child did not finish");
        return;
    }

    const LONG child_flag =
        ::InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(view.bytes() + kChildFlagOffset), 0, 0);
    std::vector<unsigned char> expected(kPatternSize);
    fill_pattern(expected.data(), kPatternSize, 77);
    const bool pattern_ok = std::memcmp(view.bytes() + kPatternOffset, expected.data(), kPatternSize) == 0;
    shm.fact_bool("child_flag_visible", child_flag == 1);
    shm.fact_bool("child_pattern_visible", pattern_ok);
    if (child_flag == 1 && pattern_ok && exited && exit_code == 0) {
        shm.supported("child process opened the named mapping and events, wrote 8 KiB that the parent "
                      "read back, and signalled through a named event");
    } else {
        shm.unsupported("child's writes were not visible to the parent, or the child failed (exit code " +
                        std::to_string(exit_code) + ")");
    }

    const LONG64 final_value = ::InterlockedCompareExchange64(counter, 0, 0);
    atomic.fact("increments_per_process", static_cast<long long>(kIncrementsPerProcess));
    atomic.fact("final_counter", static_cast<long long>(final_value));
    atomic.fact_double("concurrent_phase_ms", busy_ms);
    if (atomic.status == Status::Unverified) {
        if (final_value == 2 * kIncrementsPerProcess) {
            atomic.supported("two processes did 1000000 InterlockedIncrement64 each, at the same time, on one "
                             "aligned shared counter; final value 2000000 (no lost updates)");
        } else {
            atomic.unsupported("lost updates: final counter " + std::to_string(final_value) + ", expected " +
                               std::to_string(2 * kIncrementsPerProcess));
        }
    }
}

Check check_qpc() {
    Check check = make_check("qpc");
    LARGE_INTEGER frequency{};
    if (!::QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0) {
        check.unsupported("QueryPerformanceFrequency failed", ::GetLastError());
        return check;
    }
    LARGE_INTEGER previous{};
    ::QueryPerformanceCounter(&previous);
    long long backwards = 0;
    long long smallest = 0;
    for (int index = 0; index < 100000; ++index) {
        LARGE_INTEGER now{};
        ::QueryPerformanceCounter(&now);
        const long long step = now.QuadPart - previous.QuadPart;
        if (step < 0) {
            ++backwards;
        } else if (step > 0 && (smallest == 0 || step < smallest)) {
            smallest = step;
        }
        previous = now;
    }
    check.fact("frequency_hz", frequency.QuadPart);
    check.fact_double("tick_ns", 1.0e9 / static_cast<double>(frequency.QuadPart));
    check.fact_double("smallest_observed_step_ns", static_cast<double>(smallest) * 1.0e9 / static_cast<double>(frequency.QuadPart));
    check.fact("backwards_steps", backwards);
    if (backwards != 0 || smallest == 0) {
        check.unsupported("counter went backwards or never advanced");
        return check;
    }
    check.supported("frequency " + std::to_string(frequency.QuadPart) + " Hz; 100000 readings never went backwards");
    return check;
}

Check check_waitable_timer() {
    Check check = make_check("waitable_timer");
    bool high_resolution = true;
    Handle timer(::CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS));
    if (!timer.valid()) {
        high_resolution = false;
        check.fact("high_resolution_error", static_cast<long long>(::GetLastError()));
        timer.reset(::CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS));
        if (!timer.valid()) {
            check.unsupported("CreateWaitableTimerExW failed", ::GetLastError());
            return check;
        }
    }
    check.fact_bool("high_resolution", high_resolution);
    std::vector<double> microseconds;
    for (int index = 0; index < 10; ++index) {
        LARGE_INTEGER due{};
        due.QuadPart = -10000;  // 1 ms, relative, in 100 ns units
        const std::int64_t start = qpc_now();
        if (!::SetWaitableTimer(timer.get(), &due, 0, nullptr, nullptr, FALSE)) {
            check.unsupported("SetWaitableTimer failed", ::GetLastError());
            return check;
        }
        const DWORD waited = ::WaitForSingleObject(timer.get(), kShortWaitMs);
        if (waited != WAIT_OBJECT_0) {
            ::CancelWaitableTimer(timer.get());
            check.unsupported("timer did not fire within 2 s", waited == WAIT_FAILED ? ::GetLastError() : WAIT_TIMEOUT);
            return check;
        }
        microseconds.push_back(elapsed_ms(start) * 1000.0);
    }
    std::sort(microseconds.begin(), microseconds.end());
    check.fact("requested_us", 1000LL);
    check.fact_double("measured_min_us", microseconds.front());
    check.fact_double("measured_median_us", (microseconds[4] + microseconds[5]) / 2.0);
    check.fact_double("measured_max_us", microseconds.back());
    check.supported(std::string(high_resolution ? "high-resolution" : "standard (high-resolution flag refused)") +
                    " timer; ten 1 ms waits fired");
    return check;
}

Check check_iocp_overlapped() {
    Check check = make_check("iocp_overlapped");
    constexpr ULONG_PTR kFileKey = 0x4B58;
    constexpr ULONG_PTR kPipeKey = 0x5050;
    constexpr DWORD kBytes = 32 * 1024;

    Handle port(::CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 1));
    if (!port.valid()) {
        check.unsupported("CreateIoCompletionPort (new port) failed", ::GetLastError());
        return check;
    }

    // --- 1. Real overlapped file write + read completed through the port ---
    wchar_t directory[MAX_PATH + 2] = {};
    const DWORD length = ::GetTempPathW(MAX_PATH + 1, directory);
    const std::wstring path = (length > 0 && length <= MAX_PATH + 1 ? std::wstring(directory, length) : std::wstring(L".\\")) +
                              L"kernivex-probe-iocp-" + unique_suffix() + L".tmp";
    Handle file(::CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_OVERLAPPED | FILE_FLAG_DELETE_ON_CLOSE, nullptr));
    if (!file.valid()) {
        check.unsupported("CreateFileW (temporary overlapped file) failed", ::GetLastError());
        return check;
    }
    if (::CreateIoCompletionPort(file.get(), port.get(), kFileKey, 0) != port.get()) {
        check.unsupported("CreateIoCompletionPort (associate file) failed", ::GetLastError());
        return check;
    }

    // Operations used with the port have no event; completion packets report them.
    auto write = std::make_unique<Operation>();
    auto read = std::make_unique<Operation>();
    write->buffer.resize(kBytes);
    read->buffer.resize(kBytes);
    fill_pattern(write->buffer.data(), kBytes, 123);

    auto dequeue = [&](OVERLAPPED* expected, ULONG_PTR expected_key, DWORD& bytes, DWORD& io_error) -> bool {
        ULONG_PTR key = 0;
        OVERLAPPED* completed = nullptr;
        io_error = 0;
        const BOOL ok = ::GetQueuedCompletionStatus(port.get(), &bytes, &key, &completed, kWaitMs);
        if (!ok) {
            io_error = ::GetLastError();
        }
        return completed == expected && key == expected_key && (ok || completed != nullptr);
    };

    bool write_sync = false;
    if (::WriteFile(file.get(), write->buffer.data(), kBytes, nullptr, &write->overlapped)) {
        write_sync = true;  // a completion packet is still queued (no skip-on-success flag)
    } else if (::GetLastError() != ERROR_IO_PENDING) {
        check.unsupported("WriteFile (overlapped) failed", ::GetLastError());
        return check;
    }
    check.fact_bool("write_completed_synchronously", write_sync);
    DWORD bytes = 0;
    DWORD io_error = 0;
    if (!dequeue(&write->overlapped, kFileKey, bytes, io_error) || io_error != 0 || bytes != kBytes) {
        if (io_error == WAIT_TIMEOUT) {
            ::CancelIoEx(file.get(), nullptr);
            write.release();  // deliberate leak: completion never arrived
        }
        check.unsupported("write completion packet missing or wrong", io_error);
        return check;
    }
    if (!::ReadFile(file.get(), read->buffer.data(), kBytes, nullptr, &read->overlapped) &&
        ::GetLastError() != ERROR_IO_PENDING) {
        check.unsupported("ReadFile (overlapped) failed", ::GetLastError());
        return check;
    }
    if (!dequeue(&read->overlapped, kFileKey, bytes, io_error) || io_error != 0 || bytes != kBytes) {
        if (io_error == WAIT_TIMEOUT) {
            ::CancelIoEx(file.get(), nullptr);
            read.release();
        }
        check.unsupported("read completion packet missing or wrong", io_error);
        return check;
    }
    if (std::memcmp(read->buffer.data(), write->buffer.data(), kBytes) != 0) {
        check.unsupported("data read through the IOCP differs from data written");
        return check;
    }
    check.fact("file_bytes_written_and_read", static_cast<long long>(kBytes));

    // --- 2. A pending operation cancelled with CancelIoEx completes through the port ---
    const std::wstring pipe_name = L"\\\\.\\pipe\\kernivex-probe-iocp-" + unique_suffix();
    Handle pipe(::CreateNamedPipeW(pipe_name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                   PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 4096, 4096, 0, nullptr));
    if (!pipe.valid()) {
        check.unsupported("CreateNamedPipeW (for cancellation) failed", ::GetLastError());
        return check;
    }
    if (::CreateIoCompletionPort(pipe.get(), port.get(), kPipeKey, 0) != port.get()) {
        check.unsupported("CreateIoCompletionPort (associate pipe) failed", ::GetLastError());
        return check;
    }
    auto connect = std::make_unique<Operation>();
    if (::ConnectNamedPipe(pipe.get(), &connect->overlapped) || ::GetLastError() != ERROR_IO_PENDING) {
        check.unsupported("ConnectNamedPipe did not become pending as expected", ::GetLastError());
        return check;
    }
    if (!::CancelIoEx(pipe.get(), &connect->overlapped)) {
        const DWORD cancel_error = ::GetLastError();
        connect.release();  // operation may still be pending: deliberate leak
        check.unsupported("CancelIoEx failed", cancel_error);
        return check;
    }
    const bool got_cancel = dequeue(&connect->overlapped, kPipeKey, bytes, io_error);
    check.fact("cancelled_operation_error", static_cast<long long>(io_error));
    if (!got_cancel) {
        if (io_error == WAIT_TIMEOUT) {
            connect.release();
        }
        check.unsupported("cancelled operation's completion packet did not arrive", io_error);
        return check;
    }
    if (io_error != ERROR_OPERATION_ABORTED) {
        check.unsupported("cancelled operation completed with an unexpected status", io_error);
        return check;
    }
    check.supported("overlapped file write and read (32 KiB) completed through an IOCP and matched; "
                    "a CancelIoEx-cancelled operation completed through the IOCP with error 995");
    return check;
}

// ---------------------------------------------------------------------------
// Optional: I/O ring
// ---------------------------------------------------------------------------
#if defined(KX_IORING_COMPILED)
template <typename Function>
Function resolve(const char* name, std::string* module_found) {
    for (const wchar_t* module_name : {L"kernel32.dll", L"kernelbase.dll"}) {
        if (HMODULE module = ::GetModuleHandleW(module_name)) {
            if (FARPROC address = ::GetProcAddress(module, name)) {
                if (module_found != nullptr) {
                    *module_found = narrow(module_name);
                }
                return reinterpret_cast<Function>(reinterpret_cast<void*>(address));
            }
        }
    }
    return nullptr;
}
#endif

Check check_ioring() {
    Check check = make_check("ioring", false);
#if !defined(KX_IORING_COMPILED)
    check.unverified("not compiled: this Windows SDK has no usable ioringapi.h (NTDDI_WIN10_CO)");
    return check;
#else
    check.fact_bool("compiled_with_ioringapi_h", true);
    std::string module;
    const auto query = resolve<decltype(&::QueryIoRingCapabilities)>("QueryIoRingCapabilities", &module);
    const auto create = resolve<decltype(&::CreateIoRing)>("CreateIoRing", nullptr);
    const auto close_ring_fn = resolve<decltype(&::CloseIoRing)>("CloseIoRing", nullptr);
    const auto is_supported = resolve<decltype(&::IsIoRingOpSupported)>("IsIoRingOpSupported", nullptr);
    const auto build_read = resolve<decltype(&::BuildIoRingReadFile)>("BuildIoRingReadFile", nullptr);
    const auto submit = resolve<decltype(&::SubmitIoRing)>("SubmitIoRing", nullptr);
    const auto pop = resolve<decltype(&::PopIoRingCompletion)>("PopIoRingCompletion", nullptr);
    if (!query || !create || !close_ring_fn || !is_supported || !build_read || !submit || !pop) {
        check.unsupported("one or more I/O ring functions are not exported by kernel32.dll/kernelbase.dll");
        return check;
    }
    check.fact("exported_by", module);

    IORING_CAPABILITIES capabilities{};
    HRESULT hr = query(&capabilities);
    if (FAILED(hr)) {
        check.hresult = hr;
        check.unsupported("QueryIoRingCapabilities failed, HRESULT " + hex32(static_cast<unsigned long>(hr)));
        return check;
    }
    const auto flags = static_cast<unsigned long>(capabilities.FeatureFlags);
    const bool emulated = (flags & IORING_FEATURE_UM_EMULATION) != 0;
    check.fact("max_version", static_cast<long long>(capabilities.MaxVersion));
    check.fact("max_submission_queue_size", static_cast<long long>(capabilities.MaxSubmissionQueueSize));
    check.fact("max_completion_queue_size", static_cast<long long>(capabilities.MaxCompletionQueueSize));
    check.fact("feature_flags", hex32(flags));
    check.fact_bool("user_mode_emulation", emulated);

    IORING_CREATE_FLAGS create_flags{};
    create_flags.Required = IORING_CREATE_REQUIRED_FLAGS_NONE;
    create_flags.Advisory = IORING_CREATE_ADVISORY_FLAGS_NONE;
    HIORING ring = nullptr;
    hr = create(capabilities.MaxVersion, create_flags, 8, 16, &ring);
    if (FAILED(hr) || ring == nullptr) {
        check.hresult = hr;
        check.unsupported("CreateIoRing failed, HRESULT " + hex32(static_cast<unsigned long>(hr)));
        return check;
    }
    bool close_ring = true;
    struct RingGuard {
        decltype(&::CloseIoRing) close_fn;
        HIORING ring_handle;
        const bool* enabled;
        RingGuard(decltype(&::CloseIoRing) c, HIORING r, const bool* e) : close_fn(c), ring_handle(r), enabled(e) {}
        ~RingGuard() {
            if (*enabled) {
                close_fn(ring_handle);
            }
        }
        RingGuard(const RingGuard&) = delete;
        RingGuard& operator=(const RingGuard&) = delete;
    } guard(close_ring_fn, ring, &close_ring);

    const std::pair<IORING_OP_CODE, const char*> ops[] = {{IORING_OP_NOP, "op_nop"},
                                                          {IORING_OP_READ, "op_read"},
                                                          {IORING_OP_REGISTER_FILES, "op_register_files"},
                                                          {IORING_OP_REGISTER_BUFFERS, "op_register_buffers"},
                                                          {IORING_OP_CANCEL, "op_cancel"}};
    bool read_ok = false;
    for (const auto& [code, name] : ops) {
        const bool supported = is_supported(ring, code) != FALSE;
        check.fact_bool(name, supported);
        if (code == IORING_OP_READ) {
            read_ok = supported;
        }
    }
    if (!read_ok) {
        check.unsupported("ring created but IORING_OP_READ is not supported");
        return check;
    }

    // Test file with known content.
    constexpr UINT32 kChunk = 4096;
    constexpr UINT32 kCount = 4;
    wchar_t directory[MAX_PATH + 2] = {};
    const DWORD length = ::GetTempPathW(MAX_PATH + 1, directory);
    const std::wstring path = (length > 0 && length <= MAX_PATH + 1 ? std::wstring(directory, length) : std::wstring(L".\\")) +
                              L"kernivex-probe-ioring-" + unique_suffix() + L".tmp";
    struct FileCleanup {
        std::wstring p;
        ~FileCleanup() { ::DeleteFileW(p.c_str()); }
    } file_cleanup{path};
    std::vector<unsigned char> expected(static_cast<std::size_t>(kChunk) * kCount);
    fill_pattern(expected.data(), expected.size(), 201);
    {
        Handle writer(::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr));
        DWORD written = 0;
        if (!writer.valid() || !::WriteFile(writer.get(), expected.data(), static_cast<DWORD>(expected.size()), &written, nullptr) ||
            written != expected.size()) {
            check.unsupported("could not create the I/O ring test file", ::GetLastError());
            return check;
        }
    }

    // Queue `count` reads, submit them with ONE SubmitIoRing call, collect completions (bounded).
    // Returns 0 ok, 1 failed (nothing pending), 2 still pending (caller must leak).
    auto run_reads = [&](HANDLE file, std::vector<unsigned char>* buffers, UINT32 count, UINT32& submitted,
                         HRESULT& failure) -> int {
        submitted = 0;
        failure = S_OK;
        for (UINT32 index = 0; index < count; ++index) {
            failure = build_read(ring, IoRingHandleRefFromHandle(file), IoRingBufferRefFromPointer(buffers->data() + index * kChunk),
                                 kChunk, static_cast<UINT64>(index) * kChunk, static_cast<UINT_PTR>(index + 1), IOSQE_FLAGS_NONE);
            if (FAILED(failure)) {
                return 1;
            }
        }
        const HRESULT submit_hr = submit(ring, count, 5000, &submitted);
        if (FAILED(submit_hr)) {
            failure = submit_hr;
            if (submitted == 0) {
                return 1;
            }
        }
        UINT32 collected = 0;
        bool bad = false;
        const std::int64_t deadline = qpc_now() + qpc_frequency() * 10;
        while (collected < submitted && qpc_now() < deadline) {
            IORING_CQE cqe{};
            const HRESULT popped = pop(ring, &cqe);
            if (popped == S_OK) {
                ++collected;
                if (FAILED(cqe.ResultCode) || cqe.Information != kChunk) {
                    bad = true;
                    failure = cqe.ResultCode;
                }
            } else if (popped == S_FALSE) {
                ::Sleep(1);
            } else {
                failure = popped;
                break;
            }
        }
        if (collected < submitted) {
            return 2;
        }
        return (bad || FAILED(submit_hr) || submitted != count) ? 1 : 0;
    };

    const DWORD modes[] = {FILE_FLAG_OVERLAPPED, 0};
    const char* mode_names[] = {"overlapped", "synchronous"};
    int working = -1;
    Handle reader;
    for (int mode = 0; mode < 2 && working < 0; ++mode) {
        reader.reset(::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                   FILE_ATTRIBUTE_NORMAL | modes[mode], nullptr));
        if (!reader.valid()) {
            check.unsupported("could not open the I/O ring test file", ::GetLastError());
            return check;
        }
        auto buffer = std::make_unique<std::vector<unsigned char>>(kChunk);
        UINT32 submitted = 0;
        HRESULT failure = S_OK;
        const int outcome = run_reads(reader.get(), buffer.get(), 1, submitted, failure);
        if (outcome == 2) {
            buffer.release();
            reader.release();
            close_ring = false;
            check.unsupported("single I/O ring read never completed (resources deliberately leaked)");
            return check;
        }
        if (outcome == 0 && std::memcmp(buffer->data(), expected.data(), kChunk) == 0) {
            working = mode;
        } else {
            check.fact(std::string("single_read_") + mode_names[mode] + "_hresult", hex32(static_cast<unsigned long>(failure)));
            check.hresult = failure;
        }
    }
    if (working < 0) {
        check.unsupported("I/O ring single read failed with both handle kinds (see facts)");
        return check;
    }
    check.fact("read_handle_mode", mode_names[working]);

    auto buffers = std::make_unique<std::vector<unsigned char>>(static_cast<std::size_t>(kChunk) * kCount);
    UINT32 submitted = 0;
    HRESULT failure = S_OK;
    const int outcome = run_reads(reader.get(), buffers.get(), kCount, submitted, failure);
    check.fact("multi_submit_entries_submitted_in_one_call", static_cast<long long>(submitted));
    if (outcome == 2) {
        buffers.release();
        reader.release();
        close_ring = false;
        check.unsupported("multi-operation submission never completed (resources deliberately leaked)");
        return check;
    }
    const bool multi_ok = outcome == 0 && std::memcmp(buffers->data(), expected.data(), expected.size()) == 0;
    check.fact_bool("multi_operation_submission_ok", multi_ok);
    if (!multi_ok) {
        check.hresult = failure;
        check.unsupported("multi-operation submission failed, HRESULT " + hex32(static_cast<unsigned long>(failure)));
        return check;
    }
    check.supported(std::string("ring created; 1 read, then 4 reads in ONE SubmitIoRing call, verified (") +
                    mode_names[working] + " handle; Windows reports user-mode emulation: " + (emulated ? "yes" : "no") + ")");
    return check;
#endif
}

// ---------------------------------------------------------------------------
// Optional: ETW permissions (read-only; no tracing session is started)
// ---------------------------------------------------------------------------
bool token_member_of(WELL_KNOWN_SID_TYPE type, bool& known) {
    BYTE sid[SECURITY_MAX_SID_SIZE] = {};
    DWORD size = sizeof(sid);
    known = false;
    if (!::CreateWellKnownSid(type, nullptr, sid, &size)) {
        return false;
    }
    BOOL member = FALSE;
    if (!::CheckTokenMembership(nullptr, sid, &member)) {
        return false;
    }
    known = true;
    return member != FALSE;
}

bool token_elevated(bool& known) {
    known = false;
    HANDLE raw = nullptr;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &raw)) {
        return false;
    }
    Handle token(raw);
    TOKEN_ELEVATION elevation{};
    DWORD returned = 0;
    if (!::GetTokenInformation(token.get(), TokenElevation, &elevation, sizeof(elevation), &returned)) {
        return false;
    }
    known = true;
    return elevation.TokenIsElevated != 0;
}

Check check_etw_permissions() {
    Check check = make_check("etw_permissions", false);
    bool elevated_known = false;
    bool admin_known = false;
    bool plu_known = false;
    const bool elevated = token_elevated(elevated_known);
    const bool admin = token_member_of(WinBuiltinAdministratorsSid, admin_known);
    const bool plu = token_member_of(WinBuiltinPerfLoggingUsersSid, plu_known);
    check.fact("process_elevated", elevated_known ? std::string(elevated ? "true" : "false") : std::string("unknown"));
    check.fact("active_administrators_member", admin_known ? std::string(admin ? "true" : "false") : std::string("unknown"));
    check.fact("performance_log_users_member", plu_known ? std::string(plu ? "true" : "false") : std::string("unknown"));
    std::string outlook;
    if (elevated && elevated_known) {
        outlook = "this process is elevated, so ETW session control should be permitted";
    } else if (plu && plu_known) {
        outlook = "account is in Performance Log Users, so user-mode ETW session control should be permitted "
                  "(NT Kernel Logger still needs administrator)";
    } else {
        outlook = "not elevated and not in Performance Log Users, so ETW session control is expected to be "
                  "denied in this shell";
    }
    check.unverified("no ETW session was started (this probe never elevates); " + outlook);
    return check;
}

// ---------------------------------------------------------------------------
// Environment header
// ---------------------------------------------------------------------------
std::string registry_text(const wchar_t* value) {
    wchar_t buffer[256] = {};
    DWORD size = sizeof(buffer);
    if (::RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", value, RRF_RT_REG_SZ,
                       nullptr, buffer, &size) != ERROR_SUCCESS) {
        return "unknown";
    }
    return narrow(buffer);
}

void print_header() {
    DWORD ubr = 0;
    DWORD size = sizeof(ubr);
    const bool has_ubr = ::RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"UBR",
                                        RRF_RT_REG_DWORD, nullptr, &ubr, &size) == ERROR_SUCCESS;
    SYSTEM_INFO system{};
    ::GetNativeSystemInfo(&system);
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    ::GlobalMemoryStatusEx(&memory);

    std::printf("KERNIVEX standalone capability probe 1.0\n");
    std::printf("==========================================================\n");
#if defined(_MSC_FULL_VER)
    const long full_version = static_cast<long>(_MSC_FULL_VER);
    const long language = static_cast<long>(_MSVC_LANG);
#else
    const long full_version = 0;  // not built with MSVC
    const long language = static_cast<long>(__cplusplus);
#endif
#if defined(WDK_NTDDI_VERSION)
    const unsigned long newest_ntddi = static_cast<unsigned long>(WDK_NTDDI_VERSION);
#else
    const unsigned long newest_ntddi = 0;
#endif
    std::printf("Compiler      : MSVC %s (_MSC_FULL_VER %ld), C++ language level %ld\n", KX_COMPILER_VERSION,
                full_version, language);
    std::printf("Windows SDK   : %s (newest NTDDI in these headers: %s; compiled for NTDDI %s)\n", KX_SDK_VERSION,
                hex32(newest_ntddi).c_str(),
                hex32(static_cast<unsigned long>(NTDDI_VERSION)).c_str());
    std::printf("Target        : x64, I/O ring code compiled: %s\n",
#if defined(KX_IORING_COMPILED)
                "yes"
#else
                "no"
#endif
    );
    std::printf("Windows       : build %s%s (%s), processor %s, %lu logical processors, %.1f GiB RAM\n",
                registry_text(L"CurrentBuildNumber").c_str(), has_ubr ? ("." + std::to_string(ubr)).c_str() : "",
                registry_text(L"DisplayVersion").c_str(),
                system.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 ? "x64" : "not x64",
                static_cast<unsigned long>(system.dwNumberOfProcessors),
                static_cast<double>(memory.ullTotalPhys) / (1024.0 * 1024.0 * 1024.0));
    std::printf("==========================================================\n\n");
}

void print_check(const Check& check) {
    std::printf("[%s] %-20s %-10s %8.1f ms\n", status_label(check.status), check.id.c_str(),
                check.required ? "required" : "optional", check.ms);
    std::printf("    detail        : %s\n", check.detail.c_str());
    std::printf("    windows_error : %lu%s\n", static_cast<unsigned long>(check.windows_error),
                check.windows_error != 0 ? (" (" + error_text(check.windows_error) + ")").c_str() : "");
    if (check.hresult != 0) {
        std::printf("    hresult       : %s\n", hex32(static_cast<unsigned long>(check.hresult)).c_str());
    }
    for (const std::string& fact : check.facts) {
        std::printf("    %s\n", fact.c_str());
    }
    std::printf("\n");
    std::fflush(stdout);
}

template <typename Function>
Check timed(Function function) {
    const std::int64_t start = qpc_now();
    Check check = function();
    check.ms = elapsed_ms(start);
    return check;
}

}  // namespace

int wmain(int argc, wchar_t* argv[]) {
    if (argc >= 3 && std::wcscmp(argv[1], L"--child") == 0) {
        return run_child(argc, argv);
    }
    if (argc == 2 && (std::wcscmp(argv[1], L"--help") == 0 || std::wcscmp(argv[1], L"-h") == 0)) {
        std::printf("Usage: capability_probe.exe\n"
                    "Runs every check and prints the results. Exit code 0 = all required checks\n"
                    "SUPPORTED, 5 = at least one required check is not, 2 = bad arguments.\n");
        return kExitAllRequiredSupported;
    }
    if (argc != 1) {
        std::fprintf(stderr, "capability_probe: unknown arguments (use --help)\n");
        return kExitUsage;
    }

    print_header();

    std::vector<Check> checks;
    checks.push_back(timed(check_process_creation));
    checks.push_back(timed(check_named_pipe));
    checks.push_back(timed(check_loopback_socket));
    {
        Check shm;
        Check atomic;
        const std::int64_t start = qpc_now();
        check_shared_memory_and_interlocked(shm, atomic);
        shm.ms = elapsed_ms(start);
        atomic.ms = shm.ms;  // measured together in one cross-process session
        checks.push_back(std::move(shm));
        checks.push_back(std::move(atomic));
    }
    checks.push_back(timed(check_qpc));
    checks.push_back(timed(check_waitable_timer));
    checks.push_back(timed(check_iocp_overlapped));
    checks.push_back(timed(check_ioring));
    checks.push_back(timed(check_etw_permissions));

    int required_total = 0;
    int required_supported = 0;
    for (const Check& check : checks) {
        print_check(check);
        if (check.required) {
            ++required_total;
            if (check.status == Status::Supported) {
                ++required_supported;
            }
        }
    }

    const char* ioring = "unknown";
    const char* etw = "unknown";
    for (const Check& check : checks) {
        if (check.id == "ioring") {
            ioring = status_label(check.status);
        } else if (check.id == "etw_permissions") {
            etw = status_label(check.status);
        }
    }
    std::printf("==========================================================\n");
    std::printf("SUMMARY: %d/%d required checks SUPPORTED\n", required_supported, required_total);
    std::printf("         optional ioring          : %s\n", ioring);
    std::printf("         optional etw_permissions : %s\n", etw);
    const bool all = required_supported == required_total;
    std::printf("RESULT : %s (exit code %d)\n",
                all ? "all required IPC and IOCP capabilities available" : "at least one required capability is NOT available",
                all ? kExitAllRequiredSupported : kExitRequiredMissing);
    return all ? kExitAllRequiredSupported : kExitRequiredMissing;
}
