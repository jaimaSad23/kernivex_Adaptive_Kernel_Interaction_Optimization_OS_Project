# KERNIVEX — Beginner Guide

Version 0.1 (M00) · 16 December 2026
This guide grows with every milestone. Each milestone adds its concepts and five viva questions.

---

## Part A — The big picture

### A.1 What is a process?

A **process** is a running program with its own private memory. Two processes cannot read each other's variables directly — Windows keeps them apart for safety. If they need to cooperate, they must use **interprocess communication (IPC)**.

KERNIVEX has two processes:

- the **producer** (parent), which reads or creates log lines and sends them;
- the **consumer** (child), which receives and analyses them.

### A.2 The three "roads" (transports)

| Transport | Everyday picture | Good at | Cost |
|---|---|---|---|
| **Named pipe** | A private tube with a name, managed by Windows | Simple, reliable, ordered | Every send/receive asks the Windows kernel for help |
| **Loopback TCP** (127.0.0.1) | Sending a letter through the post office to your own address | Same code works over networks | Extra protocol work even on one machine |
| **Shared memory** | A shared whiteboard both offices can see | Very fast — no kernel involvement to move data | You must coordinate carefully so nobody reads half-written data or sleeps forever |

### A.3 Why batching matters

Asking the kernel to do something (a **system call**) has a fixed cost, like paying a toll for every trip. If you send 1 000 messages one by one, you pay 1 000 tolls. If you send them in batches of 50, you pay 20 tolls. But the first message in each batch must wait for the others — that waiting is **latency**. Batching trades latency for lower overhead. KERNIVEX tries to find the best trade-off *while the program runs*.

### A.4 Latency, throughput, P99

- **Latency:** how long one message takes from "producer handed it over" to "consumer received it".
- **Throughput:** how many messages per second get through.
- **P99 latency:** sort all latencies; P99 is the value that 99% of messages beat. It describes the *slow tail* — the experience of the unluckiest 1%. We care about P99 because averages hide bad moments.

### A.5 Synchronous vs asynchronous I/O

- **Synchronous:** "Write this, and I'll wait right here until you finish."
- **Asynchronous (OVERLAPPED):** "Start writing this; tell me later when you finish." Meanwhile the program does other work.
- **IOCP (I/O completion port):** a Windows "inbox" where all finished asynchronous operations drop a notice. One thread checks the inbox instead of watching each operation.
- Golden rule: the memory you gave to an asynchronous operation **must not be reused until Windows says it is finished**. Breaking this corrupts data silently.

### A.6 Live migration

Changing transport in the middle of a conversation without losing, duplicating or reordering any message. It works like agreeing "the last message on the old road is number 500; the next ones go on the new road", confirming that #500 arrived, and only then switching. See `docs/migration_protocol.md`.

### A.7 The four algorithm components (one line each)

| Name | Job |
|---|---|
| **DRAB** | Adjust batch size and waiting time according to how fast messages arrive and how late they are |
| **CAMO** | Switch transport only when the expected saving clearly beats the cost of switching |
| **Forecaster + uncertainty** | Predict the next half-second of traffic from the past, and say how unsure that prediction is |
| **JACO-X** | Score every sensible combination of all settings together and pick a safe, good one |

Full explanation: `docs/algorithms.md` §0.

### A.8 What "verified" means in this project

Something is **verified** only when it was built and tested **on your Windows laptop** and you saw the output. Code written by an assistant, even if it looks right, is **unverified** until then. `docs/development_status.md` is the official record.

---

## Part B — Glossary

| Term | Meaning |
|---|---|
| API | A set of functions a system offers to programs (e.g., the Win32 API) |
| Backpressure | Making a fast producer wait when the consumer cannot keep up, instead of using unlimited memory |
| Batch | Several messages sent in one operation |
| Bounded queue | A queue with a maximum size |
| CMake / Ninja | CMake describes how to build the project; Ninja runs the build quickly |
| CRC-32 | A checksum: a short number computed from data that changes if the data is corrupted |
| CTest | CMake's test runner |
| Epoch | A counter that increases each time the transport is switched |
| ETW | Event Tracing for Windows: a built-in, low-overhead tracing system; some parts need admin rights |
| Frame | One message plus its header (sequence number, length, checksum and other fields) |
| HANDLE | A Windows "ticket" that refers to a kernel object (file, pipe, event, process) |
| Hysteresis | Requiring a clear, lasting improvement before changing, to avoid flip-flopping |
| Kernel | The core of the OS, running with full privileges |
| MSVC | Microsoft's C++ compiler (`cl.exe`) |
| OVERLAPPED | The Windows structure that describes one asynchronous I/O operation |
| QPC | QueryPerformanceCounter: Windows' high-resolution clock for measuring short intervals |
| RAII | C++ technique: an object owns a resource and releases it automatically in its destructor |
| Sequence number | 1, 2, 3 and so on, attached to each message so gaps, duplicates and reordering are detectable |
| SPSC ring | A circular buffer with a single producer and a single consumer |
| System call | A request from a program to the kernel |
| Win32 | The main Windows programming interface for native programs |

---

## Part C — M00: how to save and check the files

### C.0 Opening the correct (64-bit) developer shell — do this every time you build

Visual Studio has several "Developer" shells. One of them prepares the compiler for **32-bit (x86)** programs; KERNIVEX needs **64-bit (x64)**. Open a normal PowerShell and run:

```powershell
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
& "$vs\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
cl
```

The last line must print `... for x64`. If it says `for x86`, you are in the wrong shell.

**Two Pythons.** This laptop has two Python versions: `py` starts 3.14.3 and `python` starts 3.10.11. To avoid confusion, the project will use one virtual environment created with an explicit version (`py -3.14 -m venv .venv`); after activating it, `python` means that environment's Python.

### C.1 Saving the M00 files

1. Download `kernivex_M00_patch_v2.zip`.
2. Open **PowerShell** (normal, not admin) and check what the repository folder already contains:
   ```powershell
   Set-Location "D:\kernivex_Adaptive_Kernel_Interaction_Optimization_OS_Project"
   Get-ChildItem -Force
   ```
   You should see a hidden `.git` folder. If GitHub Desktop created `README.md`, `.gitignore` or `LICENSE`, note them: the ZIP **replaces** `README.md` and `.gitignore` but does not touch `LICENSE`.
3. Extract the ZIP **into the repository root** (adjust the Downloads path if needed):
   ```powershell
   Expand-Archive -Path "$env:USERPROFILE\Downloads\kernivex_M00_patch_v2.zip" -DestinationPath "D:\kernivex_Adaptive_Kernel_Interaction_Optimization_OS_Project" -Force
   ```
4. Check the layout:
   ```powershell
   Get-ChildItem -Recurse -File -Force | Where-Object { $_.FullName -notmatch '\\.git\\' } | Select-Object -ExpandProperty FullName
   ```
5. Optionally verify that files were not corrupted in transit by comparing SHA-256 hashes with the manifest:
   ```powershell
   Get-ChildItem -Recurse -File -Force | Where-Object { $_.FullName -notmatch '\\.git\\' } | Get-FileHash -Algorithm SHA256 | Format-Table Hash, Path -AutoSize
   ```
   (Git may later convert line endings; that changes hashes but not content. Compare right after extraction.)
6. Open GitHub Desktop: the "Changes" tab should list the 13 files (as new files, or as modified files if GitHub Desktop had already committed its own `README.md`/`.gitignore`). **Do not commit yet** — first review the documents and reply in the chat.

---

## Part D — M00 viva questions (with model answers)

**Q1. What is KERNIVEX, and what is it not?**
A user-space C++20 library and toolset that lets two cooperating Windows processes exchange messages efficiently over named pipes, loopback TCP or shared memory, adapting batching and transport at run time. It is not an operating system, kernel driver, scheduler or syscall interceptor, and it gives no hard real-time guarantees.

**Q2. Why does batching reduce cost but increase latency?**
Each send has a fixed overhead (kernel transition, wake-up, completion). Batching shares that overhead across many messages, so cost per message falls. But earlier messages in a batch wait for later ones, and a full batch takes longer to transmit, so individual messages can arrive later.

**Q3. Why does the project measure P99 latency instead of only the average?**
Averages hide rare but painful delays. P99 shows the experience of the slowest 1% of messages, which is what makes systems feel unresponsive and what causes deadline misses.

**Q4. What is the difference between a Win32 call, an NT system call and a logical message?**
A logical message is one application-level message. A Win32 call is a call to a documented Windows API function such as `WriteFile`; one Win32 call may carry many messages (a batch), and some Win32 calls never enter the kernel. An NT system call is an actual transition into the kernel; it can only be observed reliably with tracing such as ETW. KERNIVEX counts them separately and reports NT syscalls as "unavailable" unless ETW provides reliable data.

**Q5. What does "joint versus independent configuration" mean in your research question?**
Independent: separate controllers tune batch size, transport, I/O depth and notification, each ignoring the others. Joint: one optimizer scores complete combinations with a single cost function, so it can see interactions (for example, a bigger batch may make shared memory unnecessary, or a transport switch may change the best batch size). The project tests whether the joint approach performs better under changing workloads; it is a hypothesis, not a proven claim.

---

## Part E — M01 explained (build foundation and capability verification)

### E.1 What M01 is, in one paragraph

M01 builds the **foundation**: a build system that only produces 64-bit Windows programs, two command-line programs that answer `--help`, a test program, and two "capability probes" that check, on the real laptop, that every Windows feature KERNIVEX will rely on actually works. M01 does **not** send any KERNIVEX messages yet. Think of it as surveying the land and pouring the foundation before building the house.

### E.2 What was implemented

| Functionality | Where | What it does |
|---|---|---|
| x64-only build | `CMakeLists.txt`, `include/kernivex/core/platform.hpp` | CMake stops unless the compiler is MSVC, the generator is Ninja and the target is x64; the header refuses to compile for anything else |
| Build information | `cmake/build_info.hpp.in` | CMake fills in version 0.1.0, milestone M01, compiler and architecture; the programs print them |
| Command-line handling | `src/core/cli.cpp` | Accepts known on/off options; rejects unknown options and options planned for later milestones with exit code 2 |
| JSON output | `src/core/json_writer.cpp` | Builds the `kernivex.capabilities.v1` JSON report |
| Text helpers | `src/core/text.cpp` | Converts Windows UTF-16 text to UTF-8; turns Windows error numbers into messages |
| Resource safety (RAII) | `include/kernivex/core/handle.hpp` | `UniqueHandle` and `MappedView` close handles and unmap memory automatically |
| Library capability probes | `src/telemetry/probe_*.cpp` | 11 core checks + optional I/O ring check, used by `kernivex_bench --probe-capabilities` |
| Report and system information | `src/telemetry/capability_report.cpp`, `system_info.cpp` | Runs all probes, times them, prints a table or JSON; reads Windows build, CPU count, RAM, elevation |
| Standalone probe | `probes/capability_probe.cpp` | Independent single-file program; tests pipes and shared memory **between two processes** |
| Environment check | `scripts/check_environment.ps1` | Read-only PowerShell report of tools, SDK, privileges and tracing tools |
| Automated tests | `tests/`, `cmake/run_cli_test.cmake` | 40 CTest tests |

### E.3 Folder structure after M01

```
CMakeLists.txt            root build: library, 2 apps, tests, standalone probe
cmake/                    build_info.hpp.in (version header template), run_cli_test.cmake (CLI test runner)
include/kernivex/core/    platform.hpp, handle.hpp, cli.hpp, json_writer.hpp, text.hpp, exit_codes.hpp
include/kernivex/telemetry/capabilities.hpp   public probe interface
src/core/                 cli.cpp, json_writer.cpp, text.cpp
src/telemetry/            probe_process, probe_ipc, probe_socket, probe_timing, probe_async,
                          probe_ioring, probe_common, system_info, capability_report (+ probe_internal.hpp)
apps/bench/main.cpp       kernivex_bench.exe
apps/demo/main.cpp        kernivex_demo.exe
tests/                    test_framework.hpp, test_main.cpp, test_unit.cpp, test_probes.cpp, CMakeLists.txt
probes/                   CMakeLists.txt + capability_probe.cpp (standalone, also buildable alone)
scripts/check_environment.ps1
docs/                     specification, reports and this guide
build/  build-probe/  logs/   generated - ignored by Git
```

### E.4 How the files connect

```
apps/bench/main.cpp ─┐                    ┌─> core: cli, text, json_writer, handle, platform
apps/demo/main.cpp  ─┼─> kernivex (static library) ─┤
tests/*.cpp         ─┘                    └─> telemetry: probes, system_info, capability_report
probes/capability_probe.cpp  (stands alone - uses no library code)
```

- `kernivex_bench` parses options with `parse_flags` (cli.cpp). For `--probe-capabilities` it calls `run_capability_probes` (capability_report.cpp). That runs each `probe_*` function and then `format_report_text` or `format_report_json`.
- Every program first calls `is_probe_child_invocation`: when the process-creation probe starts the program again with `--probe-child`, the copy simply exits with code 42.
- `kernivex_tests` calls the same probe functions directly, one per CTest test.

### E.5 The four executables

| Executable | Purpose | Try |
|---|---|---|
| `build\kernivex_bench.exe` | Future benchmark tool. Now: help, version, capability probe | `--help`, `--version`, `--probe-capabilities [--json] [--verbose]` |
| `build\kernivex_demo.exe` | Future log-processing demo (M11). Now: help and version only | `--help`, `--version` |
| `build\kernivex_tests.exe` | Test program; CTest runs it once per test name | `--list` |
| `build\capability_probe.exe` (also `build-probe\`) | Standalone environment probe | run without arguments |

Exit codes: 0 success, 2 usage error, 5 a required capability is missing (and 1, 3, 4 and 6 are reserved for later milestones).

### E.6 Important Windows APIs used in M01

| API | Plain meaning |
|---|---|
| `CreateProcessW`, `WaitForSingleObject`, `GetExitCodeProcess` | start a program, wait for it, read its exit code |
| `CreateNamedPipeW`, `ConnectNamedPipe`, `GetNamedPipeClientProcessId` | create a local pipe, accept a client, learn which process connected |
| `WSAStartup`, `socket`, `bind`, `listen`, `accept`, `WSAPoll` | Winsock TCP on 127.0.0.1 (`WSAPoll` gives a bounded wait) |
| `CreateFileMappingW`, `MapViewOfFile` | create named shared memory and map it into the process |
| `CreateEventW`, `SetEvent`, `CreateSemaphoreW`, `ReleaseSemaphore` | named signals between threads and processes |
| `InterlockedIncrement64`, `InterlockedExchange64`, `InterlockedCompareExchange64` | atomic (indivisible) operations with full memory barriers |
| `QueryPerformanceCounter/Frequency` | high-resolution clock (10 MHz here) |
| `CreateWaitableTimerExW`, `SetWaitableTimer` | timers that wake a thread; high-resolution flag |
| `ReadFile`/`WriteFile` with `OVERLAPPED`, `GetOverlappedResultEx` | asynchronous I/O and bounded waiting for its result |
| `CreateIoCompletionPort`, `GetQueuedCompletionStatus(Ex)`, `PostQueuedCompletionStatus` | completion "inbox" for asynchronous I/O |
| `CancelIoEx` | cancel a pending operation (it then completes with error 995) |
| `GetProcAddress`, `QueryIoRingCapabilities`, `CreateIoRing`, `BuildIoRingReadFile`, `SubmitIoRing`, `PopIoRingCompletion` | look up I/O ring functions at run time and use them only if present |
| `CheckTokenMembership`, `GetTokenInformation` | read-only check of elevation and group membership |

### E.7 Operating-system concepts behind M01

- **Process isolation and IPC:** processes cannot see each other's memory, so they need pipes, sockets or shared memory.
- **Kernel objects and handles:** pipes, events, mappings and processes live in the kernel; a program holds a *handle* to each and must close it (RAII does this).
- **Named objects and namespaces:** `Local\...` names are visible within one logon session; unique names prevent collisions.
- **Synchronous vs asynchronous I/O; completion ports:** see Part A.5.
- **Atomicity and memory ordering:** a plain `x++` from two processes can lose updates; `InterlockedIncrement64` cannot. The test proved 2 × 1,000,000 = 2,000,000.
- **Timer resolution:** the OS does not wake a thread at exactly the requested time; 1 ms requests took 1.03–2.01 ms.
- **ABI and architecture:** 32-bit (x86) and 64-bit (x64) programs differ. The project forces x64.
- **SDK versioning (`NTDDI_VERSION`):** headers hide newer declarations below a target level. `0x0A00000C` was needed for `ioringapi.h`.
- **Privilege separation:** everything runs as a normal user; ETW session control would need extra rights.
- **Dynamic linking:** functions normally come from DLLs through the import table; `GetProcAddress` looks them up at run time instead, so a missing function does not stop the program from starting.

### E.8 The 40 automated tests

**Unit tests (11):** logic only, no Windows I/O.

| Test | Checks |
|---|---|
| unit_json_escape | quotes, backslashes, control characters escaped; UTF-8 kept |
| unit_json_writer_structure | commas and nesting produce exact expected JSON |
| unit_json_writer_nonfinite_is_null | infinity/NaN written as `null` |
| unit_cli_supported_flags | known flags and the `-h` alias accepted |
| unit_cli_unknown_option_rejected | `--bogus` rejected as unknown |
| unit_cli_planned_option_rejected | `--mode` rejected as "not implemented yet (M08)" |
| unit_cli_value_and_stray_word_rejected | `--json=1`, `hello`, empty argument rejected |
| unit_utf8_round_trip | UTF-16 ↔ UTF-8 conversion exact |
| unit_win32_error_text | error 5 gets a real Windows message |
| unit_probe_status_names | status names are "supported/unsupported/failed" |
| unit_test_list_matches | the test names in C++ and in CMake are the same set |

**Capability tests (14 with the capability label):** these run against the real Windows APIs.

| Test | Checks |
|---|---|
| standalone_capability_probe | `capability_probe.exe` exits 0 (8/8 required) |
| probe_process_creation | child started, exit code 42 |
| probe_named_pipe | pipe exchange both ways, PID check, second instance refused |
| probe_loopback_socket | TCP over 127.0.0.1 both ways, `TCP_NODELAY` |
| probe_shared_memory | two views see the same bytes and atomic counter |
| probe_named_event | signal through a second handle; auto-reset |
| probe_named_semaphore | release 2, consume 2, over-release refused |
| probe_qpc | 10 MHz clock never goes backwards |
| probe_waitable_timer | ten 1 ms waits fire |
| probe_overlapped_io | async write; two reads in flight at once |
| probe_cancel_io | pending operation cancelled → 995 |
| probe_iocp | posted packet, write and two reads via the completion port |
| probe_report_has_all_probes | report lists all 12 probes; JSON starts with the schema |
| probe_ioring_optional | I/O ring probe is "supported" or "unsupported", never "failed" (also labelled optional) |

**Command-line tests (15):** these run the real programs and check exit codes and output.

| Test | Command → expected |
|---|---|
| cli_bench_help / cli_bench_help_short | `--help` / `-h` → exit 0, "Usage: kernivex_bench" |
| cli_bench_version | `--version` → exit 0, "0.1.0 (milestone M01" |
| cli_bench_no_action | no options → exit 2, explanation, stdout empty |
| cli_bench_unknown_option | `--bogus` → exit 2 |
| cli_bench_planned_option | `--mode drab` → exit 2, "not implemented yet" |
| cli_bench_value_on_flag | `--json=1` → exit 2 |
| cli_bench_json_without_probe | `--json` alone → exit 2 |
| cli_bench_probe_text | probe table says "11/11 core capabilities supported" |
| cli_bench_probe_json | exactly one valid JSON document; x64; 11 core probes all supported; optional ioring present |
| cli_demo_help, cli_demo_version | exit 0 with usage / version |
| cli_demo_no_action, cli_demo_unknown_option, cli_demo_planned_option | exit 2, error on stderr, stdout empty |

Result on 16 Dec 2026: **40/40 passed in 2.51 s.**

### E.9 Why PowerShell printed "NativeCommandError"

In Windows PowerShell 5.1, `program 2>&1 | Tee-Object ...` shows the first line a program writes to **stderr** as a red "NativeCommandError". `kernivex_bench --verbose` writes its progress lines to stderr on purpose, so this is a display quirk, not a failure (the exit code was 0). Using `cmd /c "... > file 2>&1"` avoids it.

---

## Part F — M01 viva questions (with model answers)

**1. What does M01 deliver, and what does it deliberately not deliver?**
A verified 64-bit build foundation: the build system, two command-line programs with `--help`, a test program, two capability probes and 40 passing automated tests. It delivers no runtime messaging, batching, migration or optimization; those start in M02.

**2. How does the project prevent a 32-bit build?**
Three ways. CMake checks that pointers are 8 bytes, and it checks that `CMAKE_CXX_COMPILER_ARCHITECTURE_ID` is `x64`. Then `platform.hpp` stops compilation with `#error` unless `_M_X64` is defined (and ARM64EC is rejected). The x86 rejection path itself has not been exercised yet.

**3. Why was `NTDDI_VERSION=0x0A00000C` needed?**
`NTDDI_VERSION` tells the SDK headers which Windows version to target. With `0x0A00000B`, this SDK's `ioringapi.h` failed to compile (`FILE_WRITE_FLAGS`, `FILE_FLUSH_MODE`). With `0x0A00000C` it compiled, so every build uses that value. The headers were not modified.

**4. What is a capability probe, and why run it before designing?**
A small program that really calls each Windows feature and checks the result. It turns assumptions ("Windows 11 should support it") into evidence, so the design never depends on a feature that doesn't work on the target machine.

**5. Why are there two probes?**
The standalone probe is independent of the main build and tests pipes and shared memory across two real processes. The integrated probe belongs to the library, runs inside `kernivex_bench`, and produces the JSON report later milestones will use. Both reported every required capability as working.

**6. How did you prove that Interlocked operations are atomic across processes?**
Parent and child each performed 1,000,000 `InterlockedIncrement64` operations at the same time on the same aligned counter in shared memory. A "ready" event made sure they started together. The final value was exactly 2,000,000, so no update was lost.

**7. What is an I/O completion port?**
A kernel queue where finished asynchronous operations post completion packets. Threads wait on it with `GetQueuedCompletionStatus(Ex)` and match each packet to its `OVERLAPPED` structure. M01 verified a 32 KiB write and read through it, and a cancelled operation arriving through it with error 995.

**8. What rule must you follow with OVERLAPPED I/O?**
Never touch, free or reuse an `OVERLAPPED` structure or its buffer until its completion has been received. The probes deliberately leak memory in the rare "never completed" case rather than break this rule. The runtime will replace that with proper tracking (development_status §6).

**9. What did the I/O ring test show, and what does it not show?**
It showed ring version 400, READ supported, four reads submitted with one `SubmitIoRing` call and verified, and no user-mode-emulation flag. It does not show fewer kernel system calls or better speed, and it says nothing about write or other untested operations.

**10. Why are the I/O ring functions loaded with `GetProcAddress`?**
So the program does not import them. On a Windows version without them, the program still starts and simply reports "unsupported", and future code can fall back to OVERLAPPED/IOCP.

**11. Why is ETW "unverified" rather than "unsupported"?**
The tools are installed, but no tracing session was started, because the account is not elevated and not in Performance Log Users. Nothing was tested, so nothing can be called unsupported. ETW is deferred to M19.

**12. What did the timer measurements reveal, and why does it matter?**
A 1 ms waitable-timer request took 1.03–2.01 ms across four runs. Batching that waits "up to w" or protects deadlines must include this overshoot, so FR-36 requires calibrating it at start-up.

**13. Are the probe durations a performance comparison? Why not?**
No. They include one-off setup such as creating processes, files and rings, they come from single runs, and they vary between runs. Real comparisons need repeated, controlled benchmarks (M08/M18).

**14. What does RAII mean, and where is it used?**
Resource Acquisition Is Initialization: an object owns a resource and releases it in its destructor. `UniqueHandle`, `MappedView`, the socket owner and the Winsock session guarantee handles, mappings and sockets are closed even on early returns.

**15. How do the tests check that `--json` output is valid and that errors go to stderr?**
`cmake/run_cli_test.cmake` runs the program and captures stdout and stderr separately. For `--json` it requires exactly one object, parses it with CMake's JSON functions and checks the schema, x64 and 11/11 core. For error cases it requires exit code 2, the error text on stderr, and an empty stdout.

---

## Part G — M02 explained (core utilities and test infrastructure)

### G.1 What M02 is

M02 builds the **toolbox** every later milestone will use: safe owners for Windows resources, a precise clock, clear error reports, a command-line parser that understands values, a JSON writer that refuses to produce broken documents, a logger, and the rules for owning asynchronous operations. It still sends **no** KERNIVEX messages. Think of M01 as the foundation and M02 as the workshop tools, sharpened and tested before construction starts.

### G.2 The pieces and how they connect

```
apps/bench, apps/demo ──> core/cli (parse_flags -> parse_command_line)
                       └─> telemetry probes (unchanged from M01) ──> core/json_writer
core/handle.hpp  UniqueHandle, MappedView ──┐
core/socket.hpp  UniqueSocket, WinsockSession├─> used by io/overlapped_op and all future runtime code
core/clock       QpcClock, conversions ─────┤
core/error       Error, Result<T> ──────────┤
core/log         log_* -> stderr ───────────┘
io/overlapped_op OverlappedOperation, OperationRegistry  (foundation for M10 IOCP and M10B I/O rings)
tests/test_m02_*.cpp  -> kernivex_tests.exe  (also plays the "--qpc-child" role)
```

| File | In one sentence |
|---|---|
| `include/kernivex/core/handle.hpp` | Closes a Windows handle or unmaps a view exactly once, automatically. |
| `include/kernivex/core/socket.hpp` | The same for sockets, plus correct WSAStartup/WSACleanup pairing. |
| `include/kernivex/core/clock.hpp`, `src/core/clock.cpp` | Reads QPC and converts ticks to ns/µs/ms without overflow or sign mistakes. |
| `include/kernivex/core/error.hpp`, `src/core/error.cpp` | Records what failed, which kind of error code it was, and the original code. |
| `include/kernivex/core/cli.hpp`, `src/core/cli.cpp` | Understands `--name value` options with limits, and rejects everything else clearly. |
| `include/kernivex/core/json_writer.hpp`, `src/core/json_writer.cpp` | Writes JSON and refuses illegal sequences such as a value without a key. |
| `include/kernivex/core/log.hpp`, `src/core/log.cpp` | Prints one tidy diagnostic line to stderr, safely from many threads. |
| `include/kernivex/io/overlapped_op.hpp`, `src/io/overlapped_op.cpp` | Tracks each asynchronous operation's life and never frees memory Windows may still use. |
| `docs/windows_api_reference.md` | Explains every Windows function we use, with links. |

### G.3 Operating-system concepts in M02

- **Handles and object lifetime.** A kernel object (event, pipe, mapping) lives while at least one handle refers to it. The test `os_handle_close_destroys_named_event` proves this: after the only handle is closed, the name can no longer be opened.
- **Ownership.** Exactly one piece of code must be responsible for closing each resource. *Move-only* types make that a compile-time rule.
- **Virtual memory.** A mapped view occupies an address range; after `UnmapViewOfFile` the range is free again (`VirtualQuery` shows `MEM_FREE`).
- **Thread-local error state.** `GetLastError` is per thread and fragile; read it immediately.
- **Error domains.** Win32 codes, Winsock codes and HRESULTs are different numbering systems.
- **Clocks.** QPC measures time finely (100 ns here), but a sleeping thread wakes late (1 ms requests took 1.0–2.0 ms in M01). Measuring and waking are different things.
- **Integer arithmetic hazards.** Overflow, early division, and signed/unsigned mix-ups can silently corrupt time values.
- **Cross-process time consistency.** Two processes can compare QPC values. The ping-pong test checks that a child's timestamp falls between the parent's "before" and "after" timestamps, within the documented 1-tick ambiguity.
- **Asynchronous I/O lifetime.** An operation started with `OVERLAPPED` belongs to Windows until its completion arrives. `CancelIoEx` only *asks* it to stop.
- **Bounded shutdown.** If an operation never completes, the program must still finish. KERNIVEX then *quarantines* the memory, meaning it deliberately never frees it, instead of risking corruption.

### G.4 The 37 new tests in plain words

- **Handles (8):** ownership moves correctly; empty and invalid values are harmless; resetting to the same handle does not close it; a closed named event really disappears; `release()` hands over without closing; 200 create/move/reset cycles leave no extra handles; an unmapped view's address range is free; a closed socket is rejected by Windows (`WSAENOTSOCK`).
- **Clock (5):** exact conversions at 10 MHz and at an awkward frequency (3 Hz); negative durations stay negative; overflow and invalid frequencies are reported; QPC never goes backwards in one thread; the 200-round cross-process ping-pong keeps the order.
- **Errors (4):** Win32 and Winsock codes with messages; HRESULT kept separate; the last error captured before it can be overwritten; exit codes and `Result<T>`.
- **CLI (7):** strings, integers, aliases, negative numbers; bounds and 64-bit overflow; missing and malformed values; duplicates, conflicts and positional words; the M01 messages unchanged; and both programs reject a repeated option (2 command-line tests).
- **JSON (3):** every illegal sequence detected; completeness check; numbers (including the largest 64-bit values) and nesting and escaping.
- **Logging (3):** line format, control characters removed, truncation without breaking a UTF-8 character; level filtering; 4 threads × 250 messages produce 1000 whole lines.
- **Async ownership (7):** a normal lifecycle; illegal steps and duplicate completions detected; a cancel request is not retirement; owner lookup and capacity; shutdown quarantines a stuck operation; a real cancelled `ConnectNamedPipe`; a real overlapped file read.

---

## Part H — M02 viva questions (with model answers)

**1. What does M02 add, and what does it deliberately not add?**
Reusable core utilities (RAII owners, QPC clock, structured errors, an extended CLI parser, a hardened JSON writer, logging) plus the ownership foundation for asynchronous I/O, 37 tests and the Windows API reference. It adds no protocol, transport, batching, IOCP engine or I/O ring runtime.

**2. Why are the RAII owners move-only?**
If an owner could be copied, two objects would both close the same handle, which is a double close. Deleting the copy operations makes that mistake impossible to compile, and moving transfers the single ownership.

**3. Why does `reset()` ignore resetting to the handle already owned?**
Otherwise it would close the handle and then keep storing it, holding a dead handle that a later close would close again (or close someone else's reused handle).

**4. How do the tests prove a resource was really cleaned up, not just that the wrapper is empty?**
They ask Windows. A closed named event can no longer be opened by name (`ERROR_FILE_NOT_FOUND`). An unmapped view's address range shows `MEM_FREE`. A closed socket fails `getsockopt` with `WSAENOTSOCK`. The process handle count returns to its starting value.

**5. Why must `WSAStartup` and `WSACleanup` be paired, and how is that guaranteed?**
Winsock counts them; an unmatched cleanup can break other code, and a missing one leaks resources. `WinsockSession` calls `WSACleanup` only if its own `WSAStartup` succeeded. It is declared before the sockets, so the sockets close first.

**6. How does the clock convert ticks without overflow or precision loss?**
It splits ticks into whole seconds and a remainder (`q = ticks / f`, `r = ticks % f`). It multiplies only the small remainder, checks every multiplication and addition, and returns "no value" if the result cannot fit in 64 bits.

**7. Why are durations signed?**
A negative duration (end before start) signals a real problem. In an unsigned type it would wrap around to an enormous positive number and silently corrupt measurements.

**8. What does the cross-process ping-pong test show?**
That timestamps taken in two processes can be compared. In 200 rounds, the parent's time before signalling ≤ the child's time ≤ the parent's time after the reply, allowing the 1-tick ambiguity Microsoft documents. It is a correctness check, not a speed measurement.

**9. Is QPC resolution the same as timer precision?**
No. QPC can measure 100 ns steps, but a thread waiting on a 1 ms timer woke after 1.0–2.0 ms in M01. Measuring time and being woken on time are different.

**10. Why must `GetLastError` be read immediately, and how does `Error::last_win32` help?**
Any later Windows call (even a memory allocation) may overwrite the value. `last_win32` takes the operation name as a plain `const char*` and reads the code as its very first statement, before anything can allocate.

**11. Why is an HRESULT not stored as a Win32 error code?**
They are different numbering systems: `0x80070005` and `5` describe "access denied" in two domains. Mixing them would print wrong messages and break comparisons. The I/O ring functions return HRESULTs.

**12. What is the CLI parser's policy for duplicate options, and why?**
Every option may appear once; a repeat is rejected with exit code 2. Silently taking the first or last value hides mistakes. This was a small, documented change from M01, where a repeated flag was accepted.

**13. How does the JSON writer prevent invalid output?**
It tracks open objects and arrays and whether a key is waiting for its value. The first illegal call (a value without a key, a mismatched end, a second top-level value) records an error, and every later call is ignored. `complete()` confirms exactly one finished document. Numbers use `std::to_chars`, so a decimal comma can never appear.

**14. What is the difference between cancelling an operation and retiring it?**
`CancelIoEx` only requests cancellation, and the operation stays "in flight". It is finished only when its completion arrives (usually error 995). Retirement happens after that, when the program has used the result. Freeing memory between the request and the completion could let Windows write into freed memory.

**15. What happens if an asynchronous operation never completes during shutdown?**
`OperationRegistry::shutdown` requests cancellation and waits until a deadline. Anything still in flight is quarantined: deliberately never freed, counted and logged. The program can still exit, and no freed memory is ever written to. The production IOCP engine (M10) will use this foundation.
