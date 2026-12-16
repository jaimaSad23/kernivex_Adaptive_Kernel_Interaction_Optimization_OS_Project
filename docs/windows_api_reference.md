# KERNIVEX — Windows API Reference

Version 1.1 (M02 verified) · 17 December 2026

This reference explains every Windows API that KERNIVEX uses now or plans to use, in plain language. Each entry gives the header, the import library, what the API does, the important parameters, the return value and error handling, who owns what, whether it blocks, the operating-system concept behind it, the KERNIVEX files that use it, common mistakes, its verification status, and the official Microsoft documentation link.

**Verification status legend**

| Status | Meaning |
|---|---|
| **VERIFIED (M01)** | Exercised by the M01 probes or tests on the author's laptop (CTest 40/40, probes 8/8 and 11/11, 16 Dec 2026) |
| **VERIFIED (M02)** | Used by M02 code or tests that passed on the author's laptop (CTest 77/77, 17 Dec 2026). "Verified" means the behaviour described was exercised by those tests, nothing more |
| **PLANNED (Mxx)** | Not used yet; planned for the named milestone |

All Microsoft Learn links below were checked against the official header index pages on 17 Dec 2026. "Kernel32.lib" etc. are the import libraries named in that documentation.

**General rules used throughout KERNIVEX**

1. Read `GetLastError()` / `WSAGetLastError()` **immediately** after the failing call (see `include/kernivex/core/error.hpp`).
2. Every handle, socket and view is owned by exactly one RAII object (`include/kernivex/core/handle.hpp`, `socket.hpp`).
3. Every wait has a timeout.
4. An `OVERLAPPED` and its buffer must not be touched until the operation's completion has been received (`include/kernivex/io/overlapped_op.hpp`).
5. Only documented APIs are used; optional APIs are looked up with `GetProcAddress`.

---

## 1. Handles, errors and messages

### CloseHandle
- **Header / library:** `handleapi.h` (via `windows.h`) / Kernel32.lib
- **Purpose:** closes a kernel-object handle; the object is destroyed when its last handle closes.
- **Parameters:** the handle.
- **Returns:** nonzero on success; 0 on failure → `GetLastError()`.
- **Ownership:** KERNIVEX never calls it directly outside `UniqueHandle` (and the standalone probe's own `Handle` class).
- **Blocking:** no.
- **OS concept:** kernel objects and handle tables; reference counting.
- **Used in:** `include/kernivex/core/handle.hpp`; `probes/capability_probe.cpp`.
- **Common mistakes:** closing twice (double close); closing pseudo-handles such as `GetCurrentProcess()`; mixing up `CloseHandle` with `closesocket`, `UnmapViewOfFile` or `CloseIoRing`.
- **Status:** VERIFIED (M01); real-cleanup tests VERIFIED (M02).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/handleapi/nf-handleapi-closehandle

### GetHandleInformation
- **Header / library:** `handleapi.h` / Kernel32.lib
- **Purpose:** reads a handle's flags; fails for an invalid handle. M02 tests use it only to confirm that a handle is still open.
- **Returns:** nonzero on success.
- **Used in:** `tests/test_m02_handles.cpp`. **Status:** VERIFIED (M02).
- **Common mistake:** using it to "prove" a handle is closed: handle values can be reused, so M02 checks object destruction by name instead.
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/handleapi/nf-handleapi-gethandleinformation

### GetProcessHandleCount
- **Header / library:** `processthreadsapi.h` / Kernel32.lib
- **Purpose:** number of open handles in a process; used to detect leaks.
- **Returns:** nonzero on success; the count goes to an out-parameter.
- **Used in:** `tests/test_m02_handles.cpp` (`os_handle_count_returns_to_baseline`). **Status:** VERIFIED (M02).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-getprocesshandlecount

### GetLastError / SetLastError
- **Header / library:** `errhandlingapi.h` / Kernel32.lib
- **Purpose:** the calling thread's last Win32 error code.
- **Error handling:** valid only right after a function that documents it sets the value on failure; any later call may overwrite it. Some functions set it on success too (for example `ERROR_ALREADY_EXISTS` from `CreateEventW`/`CreateFileMappingW`), which is why KERNIVEX calls `SetLastError(ERROR_SUCCESS)` before them.
- **Used in:** everywhere; captured by `Error::last_win32` (`src/core/error.cpp`).
- **Status:** VERIFIED (M01); immediate-capture test VERIFIED (M02).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/errhandlingapi/nf-errhandlingapi-getlasterror · https://learn.microsoft.com/en-us/windows/win32/api/errhandlingapi/nf-errhandlingapi-setlasterror

### FormatMessageW
- **Header / library:** `winbase.h` / Kernel32.lib
- **Purpose:** turns a system error code into text.
- **Parameters used:** `FORMAT_MESSAGE_ALLOCATE_BUFFER | FROM_SYSTEM | IGNORE_INSERTS`.
- **Returns:** number of characters, or 0 on failure.
- **Ownership:** with `ALLOCATE_BUFFER` the system allocates the text; the caller must free it with `LocalFree` (done in `src/core/text.cpp`).
- **Used in:** `src/core/text.cpp`, `probes/capability_probe.cpp`. **Status:** VERIFIED (M01).
- **Common mistakes:** forgetting `LocalFree`; omitting `IGNORE_INSERTS`; treating an HRESULT as a Win32 code (KERNIVEX keeps them in separate domains).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-formatmessagew

## 2. Processes

### CreateProcessW
- **Header / library:** `processthreadsapi.h` / Kernel32.lib
- **Purpose:** starts a new process (KERNIVEX starts its own executable as a child).
- **Important parameters:** application path; a **writable** command-line buffer; `bInheritHandles = FALSE`; `CREATE_NO_WINDOW`; `STARTUPINFOW`; out `PROCESS_INFORMATION`.
- **Returns:** nonzero on success; 0 → `GetLastError()`.
- **Ownership:** returns TWO handles (process and thread); both must be closed (`UniqueHandle`).
- **Blocking:** no; the child runs concurrently.
- **OS concept:** process creation, address-space isolation, handle inheritance.
- **Used in:** `src/telemetry/probe_process.cpp`, `probes/capability_probe.cpp`, `tests/test_m02_clock.cpp` (QPC ping-pong child). Production use: M04.
- **Common mistakes:** passing a string literal as the command line (the W version may modify it); forgetting to close the thread handle; accidentally inheriting handles; not quoting a path with spaces.
- **Status:** VERIFIED (M01); ping-pong child VERIFIED (M02).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-createprocessw

### WaitForSingleObject / WaitForMultipleObjects
- **Header / library:** `synchapi.h` / Kernel32.lib
- **Purpose:** wait until one (or any/all) objects become signalled, or a timeout passes.
- **Returns:** `WAIT_OBJECT_0 (+index)`, `WAIT_TIMEOUT`, `WAIT_FAILED` (→ `GetLastError()`), `WAIT_ABANDONED` (mutexes only).
- **Blocking:** yes, bounded by the timeout; KERNIVEX never uses `INFINITE`.
- **OS concept:** dispatcher objects, signalled state, blocking and wake-up.
- **Used in:** most probes; `tests/test_m02_clock.cpp` waits on {pong event, child process} so a dead child is noticed.
- **Common mistakes:** `INFINITE` waits that hang forever; ignoring `WAIT_FAILED`; assuming the wake-up happens at the exact time the object is signalled.
- **Status:** VERIFIED (M01).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-waitforsingleobject · https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-waitformultipleobjects

### GetExitCodeProcess / TerminateProcess
- **Header / library:** `processthreadsapi.h` / Kernel32.lib
- **Purpose:** read a process's exit code / end a process abruptly.
- **Returns:** nonzero on success.
- **OS concept:** process termination; exit status.
- **Used in:** probes and the M02 ping-pong test. KERNIVEX terminates only a child **it created**, and only after a bounded wait (limitation L5; the cooperative shutdown arrives in M04).
- **Common mistakes:** reading the exit code before the process ended (`STILL_ACTIVE` = 259); using `TerminateProcess` as normal shutdown (it skips cleanup).
- **Status:** VERIFIED (M01).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-getexitcodeprocess · https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-terminateprocess

### GetModuleFileNameW
- **Header / library:** `libloaderapi.h` / Kernel32.lib
- **Purpose:** full path of the running executable (to start it again as a child).
- **Returns:** length copied; 0 on failure; equal to the buffer size if truncated.
- **Used in:** `src/telemetry/probe_process.cpp`, `probes/capability_probe.cpp`, `tests/test_m02_clock.cpp`. **Status:** VERIFIED (M01).
- **Common mistake:** not detecting truncation (the probe grows its buffer).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/libloaderapi/nf-libloaderapi-getmodulefilenamew

## 3. Named pipes

### CreateNamedPipeW
- **Header / library:** `namedpipeapi.h` / Kernel32.lib
- **Purpose:** creates the server end of a named pipe `\\.\pipe\name`.
- **Important parameters:** `PIPE_ACCESS_DUPLEX`, `FILE_FLAG_OVERLAPPED` (asynchronous use), `FILE_FLAG_FIRST_PIPE_INSTANCE` (fail if the name already exists: anti-squatting), `PIPE_TYPE_BYTE`, `PIPE_REJECT_REMOTE_CLIENTS` (local only), max instances, buffer sizes, security attributes (current-user DACL planned for M04).
- **Returns:** a handle, or **`INVALID_HANDLE_VALUE`** on failure.
- **Ownership:** `UniqueHandle`.
- **OS concept:** IPC through a kernel-managed byte stream; namespaces; access control.
- **Used in:** `src/telemetry/probe_ipc.cpp`, `src/telemetry/probe_async.cpp`, `probes/capability_probe.cpp`, `tests/test_m02_operations.cpp`. Production transport: M04/M05.
- **Common mistakes:** checking for NULL instead of `INVALID_HANDLE_VALUE`; allowing remote clients; using an overlapped handle with synchronous calls (a NULL `OVERLAPPED`).
- **Status:** VERIFIED (M01).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/namedpipeapi/nf-namedpipeapi-createnamedpipew

### ConnectNamedPipe
- **Header / library:** `namedpipeapi.h` / Kernel32.lib
- **Purpose:** the server waits for a client.
- **Returns:** synchronous: nonzero when connected. Overlapped: `FALSE` + `ERROR_IO_PENDING` means pending; `FALSE` + `ERROR_PIPE_CONNECTED` means a client connected **before** the call (that counts as success).
- **Blocking:** blocks on a synchronous handle; asynchronous with `OVERLAPPED`.
- **Used in:** pipe probes; the cancellation probes; `tests/test_m02_operations.cpp` (a real pending operation for the lifecycle test).
- **Common mistake:** treating `ERROR_PIPE_CONNECTED` as a failure.
- **Status:** VERIFIED (M01).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/namedpipeapi/nf-namedpipeapi-connectnamedpipe

### WaitNamedPipeW / DisconnectNamedPipe
- **Header / library:** `namedpipeapi.h` / Kernel32.lib
- **Purpose:** the client waits (bounded) for an available pipe instance / the server disconnects a client.
- **Used in:** `probes/capability_probe.cpp` (client child), `src/telemetry/probe_ipc.cpp`. **Status:** VERIFIED (M01).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/namedpipeapi/nf-namedpipeapi-waitnamedpipew · https://learn.microsoft.com/en-us/windows/win32/api/namedpipeapi/nf-namedpipeapi-disconnectnamedpipe

### GetNamedPipeClientProcessId
- **Header / library:** `winbase.h` / Kernel32.lib
- **Purpose:** process id of the connected client: peer validation (FR-03).
- **Returns:** nonzero on success.
- **Used in:** `src/telemetry/probe_ipc.cpp`, `probes/capability_probe.cpp`. Production: M04.
- **Common mistake:** trusting a pipe client without checking it is the child process you started.
- **Status:** VERIFIED (M01).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-getnamedpipeclientprocessid

## 4. Winsock (loopback TCP)

All functions: header `winsock2.h`, library **Ws2_32.lib**. Errors come from `WSAGetLastError()`, **not** `GetLastError()`, except `WSAStartup`, which **returns** its error code directly.

| API | Purpose | Returns on failure | KERNIVEX use |
|---|---|---|---|
| WSAStartup / WSACleanup | start/stop Winsock for the process (counted pairs) | error code (WSAStartup) | `WinsockSession` (`include/kernivex/core/socket.hpp`), probes |
| socket / closesocket | create/close a socket | `INVALID_SOCKET` / `SOCKET_ERROR` | `UniqueSocket`, probes |
| bind / listen / accept / connect | 127.0.0.1 server and client | `SOCKET_ERROR` / `INVALID_SOCKET` (accept) | probes; transport M06 |
| send / recv | byte transfer (partial transfers possible) | `SOCKET_ERROR`; recv 0 = peer closed | probes; M06 |
| setsockopt / getsockopt / getsockname | `TCP_NODELAY`, timeouts, socket type, bound port | `SOCKET_ERROR` | probes; `tests/test_m02_handles.cpp` uses `getsockopt` to prove a socket is closed (`WSAENOTSOCK`) |
| WSAPoll | bounded wait for readiness before `accept` | `SOCKET_ERROR`; 0 = timeout | `src/telemetry/probe_socket.cpp`, standalone probe |
| WSAGetLastError | last Winsock error of the thread | — | `Error::last_winsock` |
| shutdown | orderly end of sending/receiving | `SOCKET_ERROR` | probes |

- **Blocking:** sockets are blocking by default; KERNIVEX bounds them with `SO_RCVTIMEO`/`SO_SNDTIMEO` and `WSAPoll`. Overlapped sockets come in M10.
- **OS concept:** the network stack; loopback interface; Nagle's algorithm (disabled with `TCP_NODELAY` so KERNIVEX controls batching).
- **Ownership:** sockets must be closed with `closesocket` before `WSACleanup`; declare `WinsockSession` before the sockets.
- **Common mistakes:** reading `GetLastError()` for socket errors; assuming one `send` sends everything; binding to `0.0.0.0` instead of 127.0.0.1; unmatched `WSAStartup`/`WSACleanup`.
- **Status:** VERIFIED (M01); `WinsockSession`/`UniqueSocket` VERIFIED (M02).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-wsastartup · https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-wsacleanup · https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-socket · https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-closesocket · https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-bind · https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-listen · https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-accept · https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-connect · https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-send · https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-recv · https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-setsockopt · https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-getsockopt · https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-getsockname · https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-wsapoll · https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-wsagetlasterror · https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-shutdown

## 5. Shared memory

### CreateFileMappingW / OpenFileMappingW
- **Header / library:** `memoryapi.h` / Kernel32.lib
- **Purpose:** create (or open by name) a section object; `INVALID_HANDLE_VALUE` as the file handle means memory backed by the paging file.
- **Returns:** a handle, or **NULL** on failure. If the name already existed, `CreateFileMappingW` still returns a handle and `GetLastError()` is `ERROR_ALREADY_EXISTS`.
- **Ownership:** `UniqueHandle`; the memory lives until the last handle *and* the last view are gone.
- **OS concept:** sections, virtual memory, sharing physical pages between processes; the `Local\` session namespace.
- **Used in:** `src/telemetry/probe_ipc.cpp`, `probes/capability_probe.cpp`, `tests/test_m02_handles.cpp`, `tests/test_m02_clock.cpp`. Production ring: M07.
- **Common mistakes:** checking for `INVALID_HANDLE_VALUE` instead of NULL; not clearing the last error before checking `ERROR_ALREADY_EXISTS`; storing process-local pointers in shared memory.
- **Status:** VERIFIED (M01).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-createfilemappingw · https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-openfilemappingw

### MapViewOfFile / UnmapViewOfFile
- **Header / library:** `memoryapi.h` / Kernel32.lib
- **Purpose:** map a section into the process's address space / remove the mapping.
- **Returns:** base address or NULL / nonzero on success.
- **Ownership:** `MappedView` calls `UnmapViewOfFile` (never `CloseHandle`).
- **Facts measured in M01:** views are aligned to the 64 KiB allocation granularity.
- **Used in:** as above; `tests/test_m02_handles.cpp` checks with `VirtualQuery` that the range is free after unmapping.
- **Common mistakes:** unmapping twice; using memory after unmapping; assuming two views have the same address.
- **Status:** VERIFIED (M01); `MappedView` cleanup test VERIFIED (M02).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-mapviewoffile · https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-unmapviewoffile

### VirtualQuery
- **Header / library:** `memoryapi.h` / Kernel32.lib
- **Purpose:** describes a virtual-memory range (state `MEM_COMMIT`/`MEM_FREE`, type `MEM_MAPPED`).
- **Returns:** bytes written to the info structure, or 0.
- **Used in:** `tests/test_m02_handles.cpp`. **Status:** VERIFIED (M02).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-virtualquery

## 6. Synchronization

### CreateEventW / OpenEventW / SetEvent / ResetEvent
- **Header / library:** `synchapi.h` / Kernel32.lib
- **Purpose:** an event is a signal: manual-reset (stays signalled until reset) or auto-reset (releases one waiter, then resets).
- **Returns:** a handle or NULL (Create/Open); nonzero on success (Set/Reset).
- **Ownership:** `UniqueHandle`.
- **OS concept:** event objects; wake-ups; the no-missed-wake-up protocol (architecture.md §3.3).
- **Used in:** probes; `tests/test_m02_clock.cpp` (ping/pong); `io/overlapped_op` (owned completion event).
- **Common mistakes:** confusing manual-reset with auto-reset; signalling before the waiter is ready without a recheck (missed wake-ups); forgetting `ERROR_ALREADY_EXISTS`.
- **Status:** VERIFIED (M01).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-createeventw · https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-openeventw · https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-setevent · https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-resetevent

### CreateSemaphoreW / OpenSemaphoreW / ReleaseSemaphore
- **Header / library:** `synchapi.h` / Kernel32.lib
- **Purpose:** counting signal with a maximum.
- **Returns:** a handle or NULL; `ReleaseSemaphore` returns 0 with `ERROR_TOO_MANY_POSTS` (298) beyond the maximum (measured in M01).
- **Used in:** `src/telemetry/probe_ipc.cpp`. **Status:** VERIFIED (M01).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-createsemaphorew · https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-opensemaphorew · https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-releasesemaphore

### Interlocked functions (InterlockedIncrement64, InterlockedExchange64, InterlockedCompareExchange64, ...)
- **Header / library:** `winnt.h` via `windows.h` (compiler intrinsics on x64)
- **Purpose:** indivisible read-modify-write operations; most provide a full memory barrier.
- **Returns:** the resulting or previous value (depending on the function).
- **Requirement:** variables must be properly aligned (64-bit values on 8-byte boundaries).
- **OS concept:** atomicity, cache coherence, memory ordering; lock-free shared counters.
- **Used in:** `src/telemetry/probe_ipc.cpp`, `probes/capability_probe.cpp` (2 × 1,000,000 cross-process increments → 2,000,000), `tests/test_m02_clock.cpp` (publishing child timestamps).
- **Common mistakes:** unaligned variables; mixing plain and interlocked access without barriers; using `WaitOnAddress` across processes (only works within one process; KERNIVEX uses named events instead).
- **Status:** VERIFIED (M01).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/sync/interlocked-variable-access · https://learn.microsoft.com/en-us/windows/win32/api/winnt/nf-winnt-interlockedincrement

## 7. Time

### QueryPerformanceCounter / QueryPerformanceFrequency
- **Header / library:** `profileapi.h` / Kernel32.lib
- **Purpose:** high-resolution counter and its ticks per second (10 MHz on the author's laptop).
- **Returns:** nonzero; Microsoft documents that it does not fail on Windows XP and later.
- **Blocking:** no (about 15–30 ns per call measured in M01).
- **OS concept:** time sources; measurement resolution vs scheduling precision. Microsoft documents that QPC results are consistent across processors and processes, with a ±1 tick ambiguity between threads (hence the 1-tick tolerance in the M02 ping-pong test).
- **Used in:** `src/core/clock.cpp` (`QpcClock`), all probes, `tests/test_m02_clock.cpp`.
- **Common mistakes:** overflow from `ticks * 1,000,000` on large values; losing precision by dividing first; converting to `double` too early; treating a negative difference as unsigned. `clock.hpp` avoids all four.
- **Status:** VERIFIED (M01); `QpcClock` and the cross-process ping-pong VERIFIED (M02).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/profileapi/nf-profileapi-queryperformancecounter · https://learn.microsoft.com/en-us/windows/win32/api/profileapi/nf-profileapi-queryperformancefrequency · Guide: https://learn.microsoft.com/en-us/windows/win32/sysinfo/acquiring-high-resolution-time-stamps

### CreateWaitableTimerExW / SetWaitableTimer / CancelWaitableTimer
- **Header / library:** `synchapi.h` / Kernel32.lib
- **Purpose:** a kernel timer that becomes signalled after a due time; `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` requests a high-resolution timer.
- **Important parameters:** due time as a **negative** value = relative, in 100 ns units.
- **Returns:** a handle or NULL / nonzero on success.
- **Blocking:** the wait on the timer blocks.
- **Measured (M01):** 1000 µs requests took 1033.7–2012.6 µs across runs: the timer wakes **late**. FR-36 requires calibrating this at start-up.
- **Used in:** `src/telemetry/probe_timing.cpp`, `probes/capability_probe.cpp`. Production: M12 (DRAB).
- **Common mistakes:** positive (absolute) vs negative (relative) due times; assuming the wake-up is exact.
- **Status:** VERIFIED (M01).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-createwaitabletimerexw · https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-setwaitabletimer · https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-cancelwaitabletimer

## 8. Files and asynchronous I/O

### CreateFileW
- **Header / library:** `fileapi.h` / Kernel32.lib
- **Purpose:** opens/creates files (and pipe clients).
- **Important flags:** `FILE_FLAG_OVERLAPPED` (asynchronous), `FILE_FLAG_DELETE_ON_CLOSE`, `CREATE_NEW`, share modes.
- **Returns:** a handle, or **`INVALID_HANDLE_VALUE`**.
- **Used in:** probes; `tests/test_m02_operations.cpp`. **Status:** VERIFIED (M01).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-createfilew

### ReadFile / WriteFile
- **Header / library:** `fileapi.h` / Kernel32.lib
- **Purpose:** read/write a file, pipe or other handle.
- **Returns:** synchronous: nonzero on success. With `OVERLAPPED`: `TRUE` (finished at once; with an IOCP a completion packet is **still** queued unless skip-on-success is set) or `FALSE` + `ERROR_IO_PENDING` (in progress); any other error = failed immediately (no completion will come).
- **Ownership:** the buffer and `OVERLAPPED` belong to Windows until completion (IO-I1). `OverlappedOperation` enforces this.
- **Used in:** probes; `tests/test_m02_operations.cpp`.
- **Common mistakes:** passing a non-NULL "bytes transferred" pointer together with an `OVERLAPPED`; reusing the `OVERLAPPED` early; treating `ERROR_IO_PENDING` as failure; partial transfers on pipes and sockets.
- **Status:** VERIFIED (M01).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-readfile · https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-writefile

### GetOverlappedResult / GetOverlappedResultEx
- **Header / library:** `ioapiset.h` / Kernel32.lib
- **Purpose:** result of an overlapped operation; `Ex` waits with a timeout.
- **Returns:** nonzero = finished successfully; 0 + `ERROR_IO_INCOMPLETE` (timeout 0) or `WAIT_TIMEOUT` = still running; 0 + other code = finished with that error (995 after cancellation).
- **Used in:** probes; `tests/test_m02_operations.cpp`. **Status:** VERIFIED (M01).
- **Common mistake:** treating a timeout as completion (the operation is still in flight).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-getoverlappedresult · https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-getoverlappedresultex

### CancelIoEx
- **Header / library:** `ioapiset.h` / Kernel32.lib
- **Purpose:** **requests** cancellation of one (or all) pending operations on a handle.
- **Returns:** nonzero if a cancel request was issued; 0 + `ERROR_NOT_FOUND` if there was nothing to cancel (it may already be completing).
- **Ownership / lifetime:** a cancel request is **not** completion: the operation still delivers exactly one completion (normally error 995). Only then may its memory be reused. `OverlappedOperation` stores the cancel result and the final status separately.
- **Used in:** probes; `tests/test_m02_operations.cpp` (`os_op_real_cancel_of_pending_connect`). **Status:** VERIFIED (M01).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-cancelioex

### CreateIoCompletionPort / GetQueuedCompletionStatus(Ex) / PostQueuedCompletionStatus
- **Header / library:** `ioapiset.h` / Kernel32.lib
- **Purpose:** create a completion port and associate handles (with a completion key); dequeue completion packets (one or many); post custom packets.
- **Returns:** `CreateIoCompletionPort`: port handle or NULL. `GetQueuedCompletionStatus`: nonzero = successful packet; 0 with `lpOverlapped == NULL` = no packet (timeout or error); 0 with `lpOverlapped != NULL` = a **failed** I/O completed (the packet is still valid).
- **OS concept:** completion-based asynchronous I/O; thread pools; the completion queue.
- **Used in:** `src/telemetry/probe_async.cpp`, `probes/capability_probe.cpp`. `OperationRegistry::find()` (M02) provides the packet → owner lookup the engine will use (M10).
- **Common mistakes:** confusing the two meanings of a FALSE return; freeing an operation when a *different* packet arrived (limitation L2); assuming completion order equals submission order.
- **Status:** VERIFIED (M01); production engine PLANNED (M10).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-createiocompletionport · https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-getqueuedcompletionstatus · https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-getqueuedcompletionstatusex · https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-postqueuedcompletionstatus

### GetTempPathW / DeleteFileW / FlushFileBuffers
- **Header / library:** `fileapi.h` / Kernel32.lib
- **Purpose:** temporary folder / delete a file / flush buffers (on a pipe: wait until the peer has read everything).
- **Used in:** probes and M02 tests. **Status:** VERIFIED (M01).
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-gettemppathw · https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-deletefilew · https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-flushfilebuffers

## 9. I/O rings (capability-dependent; M10B)

All functions: header `ioringapi.h`, library Kernel32.lib, minimum Windows build 22000. They return **HRESULT** values (S_OK on success), which KERNIVEX keeps in the HRESULT error domain. KERNIVEX never imports them: it resolves them with `GetProcAddress`, so the programs start even without I/O ring support. Builds must define `NTDDI_VERSION=0x0A00000C`: with `0x0A00000B`, this SDK's `ioringapi.h` failed to compile (verified by the author).

| API | Purpose | KERNIVEX status |
|---|---|---|
| QueryIoRingCapabilities | maximum version, queue sizes, feature flags (user-mode emulation flag) | VERIFIED (M01): version 400, no emulation |
| CreateIoRing / CloseIoRing | create/close a ring with SQ/CQ sizes | VERIFIED (M01) |
| IsIoRingOpSupported | ask whether an operation code is supported | VERIFIED (M01): NOP, READ, REGISTER_FILES, REGISTER_BUFFERS, CANCEL |
| BuildIoRingReadFile | queue a read entry (no system call yet) | VERIFIED (M01) |
| SubmitIoRing | submit queued entries, optionally wait | VERIFIED (M01): 4 entries in one call |
| PopIoRingCompletion | take one completion (S_FALSE = queue empty) | VERIFIED (M01) |

- **Ownership:** buffers given to a ring entry belong to the ring until the matching completion is popped (L4: the probe relies on closing the ring when a batch fails part-way; M10B will track built entries).
- **Common mistakes:** assuming write, flush or other operations work (they were **not** tested); importing the functions statically; treating HRESULT as Win32; claiming fewer system calls without ETW evidence.
- **Used in:** `src/telemetry/probe_ioring.cpp`, `probes/capability_probe.cpp`.
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/ioringapi/nf-ioringapi-queryioringcapabilities · https://learn.microsoft.com/en-us/windows/win32/api/ioringapi/nf-ioringapi-createioring · https://learn.microsoft.com/en-us/windows/win32/api/ioringapi/nf-ioringapi-closeioring · https://learn.microsoft.com/en-us/windows/win32/api/ioringapi/nf-ioringapi-isioringopsupported · https://learn.microsoft.com/en-us/windows/win32/api/ioringapi/nf-ioringapi-buildioringreadfile · https://learn.microsoft.com/en-us/windows/win32/api/ioringapi/nf-ioringapi-submitioring · https://learn.microsoft.com/en-us/windows/win32/api/ioringapi/nf-ioringapi-popioringcompletion

### GetProcAddress / GetModuleHandleW
- **Header / library:** `libloaderapi.h` / Kernel32.lib
- **Purpose:** find an exported function at run time / get an already-loaded module (no reference added, so nothing to free).
- **Returns:** function address or NULL / module handle or NULL.
- **OS concept:** dynamic linking; import tables; optional OS features.
- **Used in:** `src/telemetry/probe_ioring.cpp`, `probes/capability_probe.cpp`. **Status:** VERIFIED (M01).
- **Common mistake:** calling `FreeLibrary` on a `GetModuleHandleW` result.
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/libloaderapi/nf-libloaderapi-getprocaddress · https://learn.microsoft.com/en-us/windows/win32/api/libloaderapi/nf-libloaderapi-getmodulehandlew

## 10. Security and privilege checks (read-only)

| API | Header / library | Purpose | KERNIVEX use |
|---|---|---|---|
| OpenProcessToken | `processthreadsapi.h` / Advapi32.lib | open the process's access token | elevation check (`src/telemetry/system_info.cpp`); `UniqueHandle::put()` test |
| GetTokenInformation | `securitybaseapi.h` / Advapi32.lib | read `TokenElevation` | elevation check |
| CreateWellKnownSid / CheckTokenMembership | `securitybaseapi.h` / Advapi32.lib | is the token an active member of Administrators / Performance Log Users? | standalone probe `etw_permissions` |

- **OS concept:** access tokens, UAC filtered tokens (a non-elevated administrator is *not* an active Administrators member), privilege separation.
- **Status:** VERIFIED (M01): not elevated, not in Performance Log Users.
- **Docs:** https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-openprocesstoken · https://learn.microsoft.com/en-us/windows/win32/api/securitybaseapi/nf-securitybaseapi-gettokeninformation · https://learn.microsoft.com/en-us/windows/win32/api/securitybaseapi/nf-securitybaseapi-createwellknownsid · https://learn.microsoft.com/en-us/windows/win32/api/securitybaseapi/nf-securitybaseapi-checktokenmembership

## 11. Planned APIs (not used yet)

| API / area | Milestone | Purpose | Link status |
|---|---|---|---|
| Security descriptors for pipes, mappings and events (current-user DACL) | M04 | restrict IPC objects to the current user | to be verified in M04 |
| Secure random session ids and tokens | M04 | unguessable object names, socket authentication token | to be verified in M04 |
| Overlapped sockets on an IOCP | M10 | asynchronous loopback transport | to be verified in M10 |
| `BuildIoRingRegisterFileHandles`, `BuildIoRingRegisterBuffers`, `BuildIoRingCancelRequest` | M10B | registered handles/buffers, ring cancellation | functions exist in `ioringapi.h`; behaviour untested |
| ETW: `StartTrace` and related functions | M19 | attributed system-call / context-switch measurement (needs elevation or Performance Log Users) | https://learn.microsoft.com/windows/win32/api/evntrace/nf-evntrace-starttracea (checked during M00) |


## M04 additions (locally verified within M04 scope; see development_status.md §14.2)

| API / header / library | KERNIVEX source and purpose | Failure/ownership notes |
|---|---|---|
| [BCryptGenRandom](https://learn.microsoft.com/windows/win32/api/bcrypt/nf-bcrypt-bcryptgenrandom), bcrypt.h, bcrypt.lib | `src/process/identity.cpp`: independent 16-byte public ID and secret token using system-preferred RNG | NTSTATUS, not Win32/HRESULT; no RNG handle with system-preferred flag |
| OpenProcessToken, GetTokenInformation, ConvertSidToStringSidW, ConvertStringSecurityDescriptorToSecurityDescriptorW (windows.h/sddl.h, advapi32.lib) | `identity.cpp`: current user SID and protected DACL | token handle CloseHandle; converted strings/descriptors LocalFree; check return values and capture GetLastError |
| CreateNamedPipeW, ConnectNamedPipe, GetNamedPipeClientProcessId, CreateFileW (windows.h, kernel32.lib) | `control_channel.cpp`: local single-instance pipe, validated child PID before token transfer | INVALID_HANDLE_VALUE on open failure; ERROR_PIPE_CONNECTED means a client already connected; ERROR_IO_PENDING must be retired; CloseHandle only after retirement |
| ReadFile, WriteFile, WaitForMultipleObjects, CancelIoEx, GetOverlappedResult (windows.h, kernel32.lib) | `control_channel.cpp`: event-based exact byte I/O with one absolute deadline | CancelIoEx requests cancellation, not completion; preserve slot and OVERLAPPED until final completion; fatal process teardown if bounded drain fails |
| CreateJobObjectW, SetInformationJobObject, AssignProcessToJobObject, CreateProcessW, ResumeThread, TerminateProcess, GetExitCodeProcess (windows.h, kernel32.lib) | `child_process.cpp`: suspend, assign private kill-on-close job, resume; no inherited handles; only owned child terminated | job and process/thread handles via UniqueHandle; assignment failure fails startup, not an unsupervised fallback; wait for process signaled before interpreting exit status |

See [Named pipe security](https://learn.microsoft.com/windows/win32/ipc/named-pipe-security-and-access-rights), [CancelIoEx](https://learn.microsoft.com/windows/win32/api/ioapiset/nf-ioapiset-cancelioex) and [Job Objects](https://learn.microsoft.com/windows/win32/procthread/job-objects). These APIs are newly integrated in M04; M01 capability probe results are not evidence of the new session implementation.


## M05–M07 transport integration (native verification pending)

`src/transport/pipe_transport.cpp`: CreateNamedPipeW/CreateFileW, ConnectNamedPipe, GetNamedPipeClientProcessId, ReadFile/WriteFile with dedicated event and OVERLAPPED, ResetEvent, GetOverlappedResult, CancelIoEx; reuse operation storage only after retirement. `src/transport/socket_transport.cpp`: Winsock 2.2, socket, bind/getsockname, listen/accept, ioctlsocket(FIONBIO), setsockopt(TCP_NODELAY/SO_EXCLUSIVEADDRUSE), select, getsockopt(SO_ERROR), send/recv, shutdown(SD_SEND). Nonblocking baseline; capture WSAGetLastError on failure and use absolute deadlines. `src/transport/shm_transport.cpp`: CreateFileMappingW/OpenFileMappingW, MapViewOfFile/UnmapViewOfFile, CreateEventW/OpenEventW, InterlockedExchange64/InterlockedCompareExchange64 and 32-bit counterparts, SetEvent and WaitForMultipleObjects. Current-user DACL, aligned shared fields, full barriers, one writer per index, sleep/recheck/wait. Existing API reference links above cover these mechanisms; no claim of native execution of new transport implementation until author returns results.


## M08–M09 measurement APIs (implemented, native verification pending)

| API | Usage, ownership and verification |
|---|---|
| [GetProcessTimes](https://learn.microsoft.com/windows/win32/api/processthreadsapi/nf-processthreadsapi-getprocesstimes) | `windows.h`, Kernel32.lib. Query current pseudo-handle for FILETIME kernel/user CPU in 100 ns units; return nonzero on success, capture GetLastError immediately on failure. Subtract first sample from final (not wall time). No new handle to close. `src/telemetry/process_stats.cpp`. |
| [GetProcessMemoryInfo](https://learn.microsoft.com/windows/win32/api/psapi/nf-psapi-getprocessmemoryinfo) | `psapi.h`, Psapi.lib (or Kernel32 K32 export via SDK macro). `PROCESS_MEMORY_COUNTERS_EX` with correct size; PrivateUsage is sampled private commit, PeakWorkingSetSize is OS process lifetime peak, not the application ledger. Nonzero success; immediate GetLastError otherwise. No new handle. `src/telemetry/process_stats.cpp`. |
| GetProcessHandleCount | Previously exercised in M02; now also sampled with the above APIs on both runtime processes. Current-handle count is not total objects over time. |
| Sleep / QPC | `runtime/measurement.cpp` paces long waits with Sleep(1), short ones yield/recheck. Sleep is a scheduling request, not a precise or guaranteed wakeup. QPC timestamps measure actual behavior. |

No extra privileges required for querying the current process. Calls are outside the scoped transport API counter; CPU includes sampling and pacing overhead. Native M08–M09 metric values not yet available.
