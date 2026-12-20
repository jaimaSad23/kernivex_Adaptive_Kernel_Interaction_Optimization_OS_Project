# KERNIVEX — Beginner Guide

Version 1.0 (final) · 19 December 2026
This guide grew with every milestone. Each milestone adds its concepts and five viva questions. Parts A to H cover the basics, M00, M01 and M02. The parts named "Part M03" to "Part M20" and "Part Stage A" to "Part Stage C2" follow at the end, and "Part Final" has ten questions about the whole project.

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
| Ablation | An experiment that removes one component to see what it contributes |
| API | A set of functions a system offers to programs (e.g., the Win32 API) |
| Backpressure | Making a fast producer wait when the consumer cannot keep up, instead of using unlimited memory |
| Batch | Several messages sent in one operation |
| Bootstrap interval | A range for a statistic found by resampling the data many times |
| Bounded queue | A queue with a maximum size |
| CMake / Ninja | CMake describes how to build the project; Ninja runs the build quickly |
| Completion port (IOCP) | A Windows queue that collects the results of finished asynchronous I/O |
| Contention | Other programs competing for the CPU or memory while you measure |
| CRC-32 | A checksum: a short number computed from data that changes if the data is corrupted |
| CTest | CMake's test runner |
| Epoch | A counter that increases each time the transport is switched |
| ETW | Event Tracing for Windows: a built-in, low-overhead tracing system; some parts need admin rights |
| Frame | One message plus its header (sequence number, length, checksum and other fields) |
| Gather I/O | Sending from several separate buffers in one call |
| HANDLE | A Windows "ticket" that refers to a kernel object (file, pipe, event, process) |
| Hysteresis | Requiring a clear, lasting improvement before changing, to avoid flip-flopping |
| I/O Ring | A newer Windows facility for submitting many I/O requests with one call |
| Job object | A Windows object that groups processes and can kill them together |
| Kernel | The core of the OS, running with full privileges |
| MSVC | Microsoft's C++ compiler (`cl.exe`) |
| OVERLAPPED | The Windows structure that describes one asynchronous I/O operation |
| P99 | The latency that 99 percent of messages stay under |
| Paired comparison | Comparing two policies on the same seed and workload, then studying the differences |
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

---

# Parts for M03 to M20 and the gap-closing Stages A to C2

How to use this half of the guide: each part explains one milestone in plain words, names the files and the test evidence, and ends with five viva questions and model answers. The numbers (test counts) are what the author's laptop printed. If you are asked "how do you know?", the answer is always: the tests and the logs in `docs/development_status.md`.

---

## Part M03 — Messages as frames, and bounded memory

**What it is.** Two processes cannot share variables, so every message is turned into a **frame**: a 40-byte header (magic number, version, type, epoch, sequence number, time stamp, length, CRC-32 checksum) followed by the payload (at most 16,344 bytes). M03 writes the code that builds frames, checks them, and reassembles them from a byte stream that may arrive in any number of pieces. It also adds the memory pools and the bounded queue that the rest of the project reuses.

**Key ideas.**
- A byte stream has no message boundaries. The parser must cope when one frame arrives in pieces or when two frames arrive glued together.
- A **sequence number** (1, 2, 3, ...) makes loss, duplication and reordering visible. A **CRC-32** makes corruption visible.
- **Bounded** means a fixed upper limit: a 32 MiB per-process buffer budget and a queue of at most 4,096 entries. When full, callers wait or get "would block"; memory never grows without limit.

**Code and evidence.** `include/kernivex/protocol/frame.hpp`, `memory/`, `src/protocol/frame.cpp`. 21 new tests, 98 of 98 total passed. Includes feeding a maximum frame split at all 16,385 possible positions, and 100,000 frames through two producers and four workers sharing two buffer slots.

**Viva questions.**

**1. Why does a frame carry both a sequence number and a CRC?**
They catch different faults. The CRC detects bytes that changed. The sequence number detects a whole message that went missing, repeated, or arrived out of order, even when every individual frame is intact.

**2. Why is a "partial read" a normal case the parser must handle?**
Pipes and TCP are byte streams. The operating system may return only part of a frame, or several frames at once. The parser keeps state between calls, so the result is the same however the bytes are cut. The test that tries every split of a maximum frame proves this.

**3. What does "bounded queue" protect against?**
A fast producer and a slow consumer. Without a limit the queue would eat all memory. With a limit the producer is told to wait (backpressure), which is also what is measured later as queue pressure.

**4. What happens when a frame has a wrong checksum or an unknown version?**
The decoder rejects it, the error is an integrity failure with exit code 3, and the parser latches into a terminal error: it does not try to guess where the next frame starts.

**5. Why do the pools reserve their whole memory before allocating?**
So the budget is enforced up front. If the budget cannot hold the pool, creation fails immediately with a clear error instead of failing later in the middle of a run.

---

## Part M04 — Starting the child process safely

**What it is.** The producer program starts a second program (the consumer) and the two build a trusted session: a random session ID, a separate **control pipe** that only the current user can open, a HELLO/HELLO_ACK handshake, and a polite SHUTDOWN. The control channel is independent of the data transport, so the data path can change later without losing control.

**Key ideas.**
- Only a random 128-bit session ID goes on the command line. A second secret token goes through the protected pipe, not the command line.
- The producer checks that the program connected to the pipe really is the child it started (process ID check).
- The child is created suspended, put in a **Job object** that kills it if the producer dies, and then resumed. If assigning the job fails, startup stops: there is no unsupervised child.
- Every wait has a deadline. A hang is a failure, never a silent stall.

**Code and evidence.** `process/` (identity, child_process, control_channel, session), `apps/consumer/main.cpp`. 20 new tests, 118 of 118 total. Real process creation, wrong token, foreign process ID, malformed control frames, an ignored shutdown request and a consumer that exits unexpectedly are all tested.

**Viva questions.**

**1. Why not put the secret token on the command line?**
Other programs can read another process's command line. The token travels through a pipe protected by an access list for the current user only.

**2. What is a Job object used for here?**
It ties the child's life to the producer. With "kill on close", Windows ends the child automatically if the producer closes the job or crashes, so no orphan consumer is left running.

**3. What stops a different program from pretending to be the consumer?**
Three checks: the pipe name contains the random session ID, only the current user may open it, and the producer compares the connecting process ID with the child it created before it sends the token.

**4. What happens if the consumer ignores the shutdown request?**
After a bounded wait, the producer terminates only the child it created and reports an error. Waiting forever is not allowed.

**5. Is this safe against a hostile program running as the same user?**
No, and the documents say so. The same Windows user is a trust boundary: this is protection against accidents and other users, not a sandbox against malicious code with the same account.

---

## Part M05 — Named pipe transport

**What it is.** The first data road. A named pipe is a kernel object two local processes can read and write like a file. M05 creates a private pipe whose name contains the session ID and epoch, accepts only local clients, and moves framed batches in order.

**Key ideas.**
- `FILE_FLAG_FIRST_PIPE_INSTANCE` and rejecting remote clients stop other programs from creating or reaching the pipe.
- Reads and writes can be partial. The code continues at the exact byte offset until the whole frame is done.
- **Cancellation must finish before buffers are freed.** After `CancelIoEx`, the code waits until the operation has really completed; it never frees memory Windows may still write to.

**Code and evidence.** `src/transport/pipe_transport.cpp`. Six pipe tests including 100,000 messages across two processes, fragmentation, corruption and truncated streams. Part of the 133 of 133 total.

**Viva questions.**

**1. What is a named pipe, in one sentence?**
A kernel-managed byte channel with a name, used here as a one-way data road between two processes on the same computer.

**2. Why is the pipe name based on session ID and epoch?**
The ID makes the name unguessable and unique per run, and the epoch distinguishes the pipe of one transport generation from the next after a migration.

**3. What does "first pipe instance" protect against?**
Another program creating a pipe with the same name before ours, then tricking the child into connecting to it.

**4. Why must a pending read be cancelled and then waited for?**
The kernel may still be writing into your buffer. If you free the buffer before the completion arrives, memory is corrupted. Cancel only requests; completion is the proof it is safe.

**5. How is data integrity checked end to end?**
The consumer checks every frame's CRC and order, then both sides compare the message count and a rolling checksum of (sequence, payload CRC) pairs. A mismatch fails the run with exit code 3.

---

## Part M06 — Loopback TCP socket transport

**What it is.** The second road: a TCP connection on 127.0.0.1 (the computer talking to itself). It is slower to set up than a pipe but shows how a different kernel path behaves.

**Key ideas.**
- Winsock 2.2, a random free port (`127.0.0.1:0`), exclusive bind, exactly one accepted connection, and the listening socket is closed right after.
- `TCP_NODELAY` turns off Nagle's delay so small writes are not held back.
- The first frame sent is an **AUTH** frame with the 16-byte token, so a stray connection cannot inject data.

**Code and evidence.** `src/transport/socket_transport.cpp`. Five tests (wrong token, closed listener, timeouts, disconnect, a 100,000-message integrity run). Stage A later changed the send path (Part Stage A).

**Viva questions.**

**1. Why bind to 127.0.0.1 and port 0?**
127.0.0.1 keeps traffic inside the computer; port 0 lets Windows choose a free port, so there are no fixed, guessable ports.

**2. Why close the listening socket after one connection?**
Only one peer is ever expected. Closing it removes the window in which another program could connect.

**3. What is Nagle's algorithm and why disable it?**
TCP may wait to combine small writes. That adds delay to latency-sensitive messages, so `TCP_NODELAY` sends immediately; batching is then done deliberately by KERNIVEX, not accidentally by TCP.

**4. How is the connecting peer authenticated?**
By the token in the first AUTH frame, which came from the already validated control handshake. It is bound to the epoch.

**5. Is the socket transport encrypted?**
No. It is loopback only and uses a token for identity, not secrecy. The documents state that code running as the same user is not defended against.

---

## Part M07 — Shared memory transport

**What it is.** The third road: both processes map the same piece of memory and pass frames through a ring of 16 KiB slots, with named events to wake a sleeping reader. It avoids copying through the kernel, so it can be fastest, but it needs careful synchronization.

**Key ideas.**
- A ring buffer with one producer and one consumer: the producer fills slots, the consumer empties them, indices wrap around.
- **Memory barriers** (interlocked operations) make sure a slot's contents are visible before its "published" flag.
- **Sleep flag protocol:** the reader announces it is going to sleep, checks the ring once more, and only then waits. This closes the "lost wake-up" race where data arrives just as the reader goes to sleep.
- The mapping's size is reserved from the process budget before mapping.

**Code and evidence.** `src/transport/shm_transport.cpp`. Five tests including a 100,000-message run and 20,000 transfers with a tiny ring that forced constant sleeping and waking.

**Viva questions.**

**1. Why can shared memory be faster than a pipe?**
The data is not copied by the kernel on every transfer. The processes read and write the same memory. What remains is synchronization and waking.

**2. What is a "lost wake-up" and how is it avoided?**
The reader checks "is there data?", sees none, and before it sleeps the writer adds data and signals; the signal is lost and the reader sleeps forever. The reader first sets a "sleeping" flag and then rechecks the ring, so either it sees the data or the writer sees the flag and signals.

**3. What is a memory barrier and why is it needed?**
CPUs and compilers may reorder memory operations. A barrier forces the slot's contents to be visible before its published marker, so the other process never reads a half-written slot.

**4. What happens when the ring is full?**
The sender applies bounded backpressure: it waits (with a deadline) for the reader to free slots, and flushes any pending notification first so a sleeping reader cannot strand it.

**5. Why is the mapping named with the session ID and limited to the current user?**
So only the intended consumer can open it and other users cannot read or corrupt the messages.

---

## Part M08 — Measuring honestly: workloads, histogram, counters

**What it is.** M08 turns the transports into a **measured benchmark**. A generator creates reproducible traffic (steady, bursty, mixed sizes, alternating, deadline, slow consumer). Every message's latency is measured across the two processes with the high-resolution clock and summarised in a fixed-size histogram. CPU, memory and operation counts are reported separately.

**Key ideas.**
- **Offered load** is paced by a deterministic schedule. The same seed gives the same arrival pattern; timing itself is still real and varies.
- Latency is measured from the moment a message is offered to the moment the consumer receives it, so it includes waiting in queues.
- **Histogram:** 4,096 bins on a logarithmic scale give P50, P95, P99 and max with at most 1 percent upward error, in fixed memory.
- Counters are never mixed: logical messages, Win32 wrapper calls, submissions, completions and notifications are different numbers. None of them is a system-call count.

**Code and evidence.** `workload/`, `telemetry/histogram`, `runtime/measurement`, `apps/bench`. 10 tests; part of 151 of 151.

**Viva questions.**

**1. Why report P99 and not only the average?**
The average hides the slow tail. A system can have a low average and still make one message in a hundred very late. P99 is the delay that 99 percent of messages stay under.

**2. Why is a fixed-bin histogram used instead of storing every latency?**
Storing millions of values costs memory and time. The log-scale histogram has constant size and a known error bound.

**3. What makes a benchmark run reproducible?**
The same binary, seed, workload and settings produce the same generated message stream. The measured times still vary, which is why repeated runs and statistics are needed.

**4. Why are "Win32 calls" not called "system calls"?**
A Win32 call may cause zero, one or many kernel transitions. Counting wrapper calls is honest and available; counting kernel system calls needs tracing (Part M19), so it is labelled unavailable.

**5. What is a deadline miss here?**
A message whose delivery took longer than the configured soft deadline (default 5 ms in the experiments). It is counted and reported; Windows gives no hard real-time guarantee.

---

## Part M09 — Batching and notification policies

**What it is.** Sending several messages in one operation saves per-call overhead. M09 adds the first policies: **static** (one message per send), **fixed** (batch up to b messages or wait at most w microseconds), and **queue-adaptive** (send whatever is ready without waiting). For shared memory it adds four **notification policies**: per message, per batch, sleep-flag and grouped.

**Key ideas.**
- Batching trades **latency** (messages wait to be grouped) for **throughput and CPU** (fewer calls).
- A batch is limited to 128 frames and 64 KiB.
- Notification (waking the reader) is a cost too; sending one wake-up per batch instead of per message reduces calls but may delay the reader.

**Code and evidence.** `runtime/benchmark.cpp`, notification code in the shared-memory transport. 8 tests, 151 of 151 total, including 1 million same-process hand-offs.

**Viva questions.**

**1. Why can batching reduce CPU time?**
Each Windows call has a fixed cost. One call carrying 16 messages pays that cost once instead of 16 times.

**2. What is the price of batching?**
A message may wait for others to arrive, so its latency grows. The wait limit `w` bounds that delay.

**3. Why does the queue-adaptive policy not wait?**
It sends whatever is already queued. Under heavy load batches become large by themselves; under light load it behaves like static sending. It adapts without a timer.

**4. When would "one notification per batch" be a bad choice?**
If the consumer is asleep and the batch is large or slow to form, the first messages sit unannounced. Per-message wake-ups cost more calls but wake the reader sooner.

**5. Why must a full ring flush a pending notification?**
Otherwise the sender could wait for space while the receiver sleeps waiting for a notification that was deferred: a deadlock. The code flushes at the ring-full boundary.

---

## Part M10 — IOCP: asynchronous I/O with a completion port

**What it is.** **Synchronous** I/O makes a thread wait while Windows does the work. **Asynchronous** I/O starts the operation and continues; Windows later reports completion. An **I/O completion port (IOCP)** is the Windows queue that collects those completion reports. M10 adds `--exec iocp` for pipes and sockets and a bounded file reader.

**Key ideas.**
- Each request has an OVERLAPPED structure and a buffer that must stay valid until its completion is retired.
- One private completion port, a fixed table of at most 16 outstanding requests, and a single owner thread.
- Ordered IPC allows one outstanding transfer (depth 1); file reads can have up to 16 in flight at once but their results are exposed in original offset order.

**Code and evidence.** `io/completion_port.*`, `io/file_reader.*`. 11 tests; part of 164 of 164. Stage A later made completion retrieval batched.

**Viva questions.**

**1. What is the difference between synchronous and asynchronous I/O?**
Synchronous: the call returns when the work is done. Asynchronous: the call returns at once, and completion is delivered later through an event or a completion port.

**2. What is a completion port?**
A kernel queue to which Windows posts the result of finished I/O operations; a thread takes results from it.

**3. Why must buffers stay alive until completion?**
Windows may be writing into the buffer or reading from it at any moment until the completion is delivered. Freeing it early is a memory-corruption bug.

**4. Why does file I/O use depth up to 16 but IPC only depth 1?**
Messages must stay in order and share one stream, so overlapping transfers add risk and little benefit. Disk reads at different offsets are independent, so several can overlap safely.

**5. What does the test for cancellation prove?**
That a cancelled request is still retired: its completion arrives and is accounted for, and nothing is left pending when the engine stops.

---

## Part M10B — Windows I/O Ring for file reads

**What it is.** The I/O Ring is a newer Windows facility that lets a program put many read requests into a shared submission queue and submit them with one call, then collect results from a completion queue. KERNIVEX uses it for file reads when the computer supports it and falls back to IOCP when it does not.

**Key ideas.**
- Functions are looked up at run time (`GetProcAddress`) so the program still starts on systems without the ring.
- Only READ operations are used, one non-waiting submit per group, and every submitted completion is popped before buffers are reused.
- Any problem before submission, or after all completions are retired, makes the reader drop the ring and retry the same group with IOCP, so data is never skipped or repeated.

**Code and evidence.** `file_reader.cpp`. 3 tests. The verbose native test printed 20 reads, 5 submissions, 20 completions, no IOCP completions and no fallback on the author's laptop.

**Viva questions.**

**1. Why is the I/O Ring interesting for a systems course?**
It reduces the number of kernel transitions by batching submissions: five submit calls moved twenty reads.

**2. How do you know the ring really ran, not the fallback?**
The test prints the backend and counters. A passing test alone is not proof; the printed counts (5 submissions, 0 fallback) are.

**3. What does "fallback" guarantee?**
That a failed ring attempt cannot lose or duplicate file data: the same group is read again through IOCP.

**4. Why not use WRITE or registered buffers?**
They are not needed for reading logs and would add risk. The project uses only documented, minimal features.

**5. Why are ring functions loaded dynamically?**
So the project builds and runs on Windows versions or SDKs without them; the capability is checked, never assumed.

---

## Part M11 — The log-processing demo

**What it is.** A real application on top of the runtime: read a log file (or generate one), send each line to the consumer process through the chosen transport, and let both processes count severities, status codes and latencies. It answers "does this help a real program?" (research question RQ5).

**Key ideas.**
- Lines are split exactly: LF and CRLF kept, a last line without newline accepted, empty files and lines over 16,344 bytes rejected.
- Both processes compute the summary independently from their own view of the stream and compare them (and the byte stream's digest). It is an integrity check using the same parser, not two different parsers.
- `--input PATH` or `--generate-lines N` (default 200,000).

**Code and evidence.** `runtime/log_records.*`, `apps/demo`. 8 tests; part of 178 of 178. A 20,000-line run matched count, checksum and summary. Stage C1 later compares mechanisms on the same log.

**Viva questions.**

**1. Why is a log processor a reasonable test application?**
It reads a file, splits records, sends them between processes and aggregates results, which exercises file I/O, IPC and a real computation.

**2. How do you know the demo's answer is right?**
The producer and the consumer each count from their own stream and the two summaries and the byte digest must match; a mismatch fails the run.

**3. What input does the demo reject and why?**
Empty files, lines over 16,344 bytes (they cannot fit a frame) and more than 5,000,000 records (the bounded limit).

**4. Why generate logs from a seed?**
So every policy processes exactly the same data, which makes comparisons fair and repeatable.

**5. Does the demo prove the optimizer helps?**
No. It proves correct operation. Whether it is faster comes only from repeated paired measurements (Stage C1).

---

## Part M12 — DRAB and timer calibration

**What it is.** DRAB (Deadline-aware Rate-Adaptive Batching) automatically chooses batch size and waiting time while the program runs. It increases the batch when sending is the bottleneck and decreases it when messages are getting late.

**Key ideas.**
- **AIMD** (additive increase, multiplicative decrease): grow slowly while safe, shrink fast when late, like TCP congestion control.
- It watches measured P99 from the consumer against the deadline T: above 0.9 T is late, below 0.8 T is comfortable.
- It never waits longer than the estimated time to fill a batch and never longer than T/2.
- **Timer calibration:** Windows timers are coarse (a 1 ms wait often wakes after 1 to 3 ms), so the controller measures its own overshoot instead of assuming precision.

**Code and evidence.** `optimization/drab.*`, `SAMPLE_MARK` feedback messages every 50 ms. 6 tests; 178 of 178 total. One 20,000-line demo run recorded a 3 ms timer overshoot and one-record batches, and the status log says explicitly not to infer a speedup from it.

**Viva questions.**

**1. What does AIMD mean and why use it?**
Add a little when things go well, cut sharply when they go badly. It converges to a safe operating point and recovers quickly from overload.

**2. Why does DRAB need feedback from the consumer?**
Latency is only known at the receiver. The consumer reports P99 and counts every 50 ms so the sender can react.

**3. What is timer overshoot and why does it matter?**
Asking to sleep 500 µs may wake after 2 to 3 ms. A controller that assumes exact sleeps would plan wrongly, so the overshoot is measured and a guard flushes batches before they become too late.

**4. Why is DRAB not always better than static sending?**
Batching adds waiting. At low rates a batch of one is optimal; DRAB must be able to choose that, and in the 20,000-line example it did.

**5. What is a soft deadline?**
A target delivery time that is measured and reported, with no guarantee. Windows is not a hard real-time system.

---

## Part M13 — Live migration between transports

**What it is.** Switching the road (pipe, socket, shared memory) while messages are flowing, without losing, duplicating or reordering any, across all six ordered pairs.

**Key ideas.**
- An **epoch** number marks which transport generation a message belongs to. Sequence numbers keep counting across epochs.
- Steps: a marker stops the receiver at a known point, the new road is created and checked, the old road is drained (DRAIN_MARK), the receiver confirms (DRAINED), the sender commits and the receiver acknowledges, then both switch.
- **Rollback:** a failure before commit aborts cleanly back to the old road. If it cannot be proven safe, the run fails instead of guessing. An unclear commit is exit code 6.
- A simple **threshold policy** (more than 30,000 messages per second for 3 samples goes to shared memory, below 10,000 returns) is the first, uncalibrated baseline.

**Code and evidence.** `runtime/migration*`, `docs/migration_protocol.md`. 13 tests, 191 of 191 total: all six pairs, rollback and retry, lost commit acknowledgement, slow consumer, 100 migrations in a row. Measured pauses ranged from about 0.5 ms (shared memory to pipe) to about 7 ms (pipe to socket), one sample each.

**Viva questions.**

**1. Why can't you just close the old pipe and open the new one?**
Messages in flight on the old road would be lost or reordered. The drain marker proves everything sent on the old road arrived before the new road is used.

**2. What is an epoch for?**
It labels the transport generation. A late or stray frame from an old transport is recognised and rejected instead of being mixed into the stream.

**3. What happens if the new road cannot be set up?**
The migration is aborted before commit (ABORT_ACK) and the old road continues. The run is not harmed.

**4. What does exit code 6 mean?**
Migration ambiguity: after the commit step the sender could not prove whether the receiver switched. The project refuses to continue guessing.

**5. Why did the first M13 test attempt fail and what changed?**
A counter test required exactly equal submissions and completions, but TCP counts an attempt that returned "would block" without a completion. The test was corrected (the code was not) to bound the gap by the measured waits, and all earlier tests were kept.

---

## Part M14 — CAMO: cost-aware migration

**What it is.** Migration costs time (a pause, CPU on both sides). CAMO decides whether switching is worth it: only if the expected saving clearly exceeds the cost.

**Key ideas.**
- Benefit = (cost of the current road minus cost of the candidate road) x a conservative message rate x half a second. Required: benefit strictly greater than **1.25 times** the estimated migration cost.
- **Hysteresis:** the same candidate must win 3 consecutive decisions.
- **Cooldown:** 2 seconds after a switch, doubling after rollbacks (4, 8, 16 s).
- The migration cost per ordered pair is learned from real migrations (pause time x affected records plus CPU), by exponential smoothing.
- Without a calibration file the costs are provisional priors and labelled so.

**Code and evidence.** `optimization/camo.*`. 7 tests, 198 of 198 total. A paced 120,000-message run had 104 decisions and 1 approved migration; 97 decisions found insufficient benefit. "No migration" is a legitimate decision.

**Viva questions.**

**1. Why is a safety margin of 1.25 used?**
Estimates are uncertain. Requiring a 25 percent larger benefit avoids switching on noise and protects against a bad estimate.

**2. What is the purpose of the cooldown?**
To stop flapping. A switch causes a pause and unsettles measurements, so another switch right away is rarely wise; after a rollback the wait grows.

**3. Why does CAMO use a lower estimate of the message rate?**
To be conservative: the benefit is only counted for traffic that is very likely to occur.

**4. Is "CAMO migrated once" evidence that CAMO is good?**
No. It shows the mechanism works. Only repeated paired runs can show a benefit, and none was claimed from this run.

**5. How does CAMO learn the real cost of a migration?**
After a migration (or clean rollback) it measures wall pause, CPU of both processes and the affected records, and updates the pair's estimate with weight 0.25.

---

## Part M15 — Measured calibration and the causal forecaster

**What it is.** Two ingredients for smarter decisions: a table of **measured costs** from this laptop (calibration), and a **forecaster** that predicts the coming message rate and says how uncertain it is.

**Key ideas.**
- **Calibration:** run real sweeps (3 transports, sync and IOCP, 4 notification policies, payload sizes 64/256/4096/16344, batch 1 and 16) and fit a cost model by non-negative least squares. It is machine-specific, so it is regenerated on the evaluation laptop and uses disjoint seeds (1000 to 1999).
- **Holt forecasting:** a smoothed level and trend predict the rate H = 10 intervals ahead using only past data (causal; no peeking at the workload schedule).
- **Uncertainty:** the last 64 prediction errors give an empirical error bound (the 90th percentile). Two huge errors in a row reset the model and widen the bound.

**Code and evidence.** `optimization/forecast.*`, `scripts/calibrate.py`. 7 tests, 205 of 205 total. 64 native calibration runs produced 32 profiles.

**Viva questions.**

**1. What does "causal" mean for a forecaster?**
It uses only observations up to now. A test checks it cannot depend on future values.

**2. Why calibrate on separate seeds from the evaluation?**
Otherwise the model would be tuned on the very data it is judged on, which inflates results.

**3. How is uncertainty measured without assuming a distribution?**
From the actual past forecast errors (an empirical percentile), not from a formula that might not fit bursty traffic.

**4. What is a "workload shift" and how is it handled?**
A sudden change in the traffic pattern. If two consecutive errors exceed three times the usual bound, the forecaster resets and widens its interval so decisions become cautious.

**5. Why does the calibration never extrapolate?**
Outside the measured payload sizes the cost is unknown. It uses the smallest measured size that is large enough and refuses to invent values beyond the largest.

---

## Part M16 — Independent, reactive and predictive policies

**What it is.** The comparison group for the research question. **Independent** optimization runs DRAB (batching) and CAMO (transport) separately. **Reactive JACO** and **predictive JACO** choose batching, transport and waiting **together** by minimizing one weighted objective; reactive uses the last observed rate, predictive uses the forecast.

**Key ideas.**
- JACO enumerates the three transports, power-of-two batch limits and seven wait limits at each batch boundary and scores them with six weighted terms (latency, calls, CPU, memory, deadline risk and migration cost).
- The objective is normalized by a common reference (the best matching calibration profile) so the terms are comparable.
- Migration is still gated by CAMO.

**Code and evidence.** `optimization/jaco.*`. 7 tests, 212 of 212 total. One alternating run: independent P99 1.45 ms; reactive JACO 19.3 ms with 35.8 percent deadline misses; predictive JACO 0.63 ms. One run each, so no conclusion; M18 repeats them.

**Viva questions.**

**1. What is the research idea of "joint" optimization?**
Batching and transport choice affect each other (a big batch changes which transport is best), so optimizing them together might beat optimizing each alone.

**2. Why is one run per mode not enough to say predictive is better?**
Run-to-run variation on a laptop is large. One lucky or unlucky run proves nothing; repeated paired runs and intervals are needed.

**3. What is the difference between reactive and predictive?**
Reactive reacts to what just happened. Predictive acts on a forecast of what is about to happen.

**4. Why normalize the objective?**
Microseconds, call counts and bytes have different units. Dividing by a reference puts them on one scale so weights mean something.

**5. Why does JACO keep CAMO for migration?**
Migration is expensive and risky; the cost-aware gate stops the objective from switching roads for tiny gains.

---

## Part M17 — JACO-X: uncertainty-aware joint optimization

**What it is.** JACO-X is the full proposal: JACO plus the uncertainty interval, plus two more decisions (shared-memory notification policy and file read depth). It uses the interval to be careful: the upper rate bound checks that a candidate can keep up, the lower bound decides whether a migration is really worth it.

**Key ideas.**
- Nominal cost uses the point forecast; **feasibility** uses the upper bound (utilisation below 0.85); the **benefit** of migration uses the lower bound.
- When the evidence is not ready (not enough matured forecasts), it uses **SAFE_DEFAULT**: batch 1, no waiting, depth 1.
- File read depth may be 1, 2, 4 or 8; ordered IPC depth is always 1.
- Three ablation switches exist at M17: no-depth (A3), no-notify (A4), no-uncertainty (A2).

**Code and evidence.** `optimization/jaco.*`, `io/file_reader.*`. 7 tests, 219 of 219 total. In one alternating run: JACO-X P99 204 µs, fixed per-batch notification 1013 µs, point-only 221 µs with 37 misses. One run each.

**Viva questions.**

**1. Why use the upper bound for feasibility and the lower bound for benefit?**
Be pessimistic about load when checking whether you can cope, and pessimistic about the gain when deciding whether to pay a switching cost.

**2. What is SAFE_DEFAULT for?**
When the forecaster has no trustworthy evidence, the safest choice is the simplest: send immediately, no waiting.

**3. What does the no-uncertainty ablation remove?**
The interval: it uses only the point forecast for feasibility and CAMO and drops the width term. Comparing with the full policy shows what uncertainty adds.

**4. Why can't read depth be raised for ordered IPC?**
Ordered messages share one stream; overlapping transfers could reorder them and gain nothing.

**5. Is "JACO-X was better in that run" a result?**
No. It is an observation. The M18 repeated paired analysis is the evidence, and it does not show a consistent advantage.

---

## Part M18 — Repeatable experiments and honest statistics

**What it is.** A runner that executes every planned run one at a time, with a separate warm-up process first, and an analyzer that rejects anything with an integrity problem and produces tables with medians, interquartile ranges and **paired bootstrap confidence intervals**.

**Key ideas.**
- **Profiles:** smoke (24 runs), standard (720 runs: 12 variants x 6 workloads x 2 sizes x 5 seeds, 100,000 messages), full (3,600). Stage B adds ablation (420) and contention (270).
- Variants and workloads are shuffled with a fixed seed inside each seed block, so slow drift of the laptop does not favour one policy.
- **Paired comparison:** the same seed and workload for treatment and baseline, take the P99 difference, and bootstrap its median. If the 95 percent interval includes zero the verdict is "inconclusive".
- The fixed baseline is chosen once, from calibration runs, before any evaluation.

**Code and evidence.** `scripts/run_benchmarks.py`, `analyze_results.py`. Smoke 24 of 24 and standard 720 of 720 passed. Result: JACO vs independent 0 better / 3 worse / 9 inconclusive; predictive vs JACO 0/0/12; JACO-X vs predictive 3/0/9; JACO-X vs fixed 0/5/7. RQ2 and RQ3 not supported; RQ4 inconclusive.

**Viva questions.**

**1. Why a separate warm-up run before each measurement?**
The first run of a process pays one-time costs (cold caches, lazy loading). A separate 10 percent warm-up process absorbs them; the measured controller still starts cold.

**2. What is a paired bootstrap interval?**
Resample the per-seed differences many times, take the median each time, and use the 2.5th and 97.5th percentiles. If zero is inside, the data do not show a difference.

**3. Why shuffle the run order?**
Laptops warm up, throttle and have background activity. Random order spreads that over all variants instead of penalizing the ones that ran last.

**4. What does "0 better, 5 worse" for JACO-X vs fixed mean?**
In 5 of 12 workload/size cells JACO-X had a significantly higher P99 than the best fixed setting; in none was it significantly lower. We report that as it is.

**5. Does a negative result make the project a failure?**
No. A properly measured, honestly reported negative result answers the research question. What would be wrong is hiding it.

---

## Part M19 — ETW probe: system calls and context switches

**What it is.** The proposal wanted counts of system calls and context switches, which Windows exposes through **ETW** (Event Tracing for Windows). M19 tried to start a kernel trace session from a normal account.

**Key ideas.**
- Kernel tracing needs administrator rights or membership in a performance group.
- The probe reported status `blocked`, stage `StartTrace`, Win32 error 5 (access denied), all counts null.
- The project rule is that nothing runs as administrator and no security feature is weakened, so the counts are reported as **unavailable**, never estimated.

**Code and evidence.** `tools/etw/m19_probe.cpp`, evidence `results/curated/evidence/M19-etw-report.json`.

**Viva questions.**

**1. What is ETW?**
A built-in, low-overhead tracing facility of Windows that can record events such as context switches and system calls.

**2. Why did the probe fail?**
Win32 error 5 means access denied: starting a kernel trace session requires privileges the normal user account does not have.

**3. Why not just run it as administrator?**
The project requirements forbid needing administrator rights, and running tools elevated would also weaken the evidence that the runtime works for normal users.

**4. What do you report instead?**
Win32 wrapper-call counts, submissions, completions and notifications, each labelled for what it is, and "unavailable" for system calls and context switches.

**5. What would you do with more time or permission?**
Add the user to the Performance Log Users group or run the probe once elevated, then attribute events to the two process IDs and report lost-event counts.

---

## Part M20 — The results dashboard

**What it is.** A small local web page (Flask) that shows the experiment results: bars with medians and interquartile ranges, the paired comparison table and the experiment conditions. It listens only on 127.0.0.1.

**Key ideas.**
- It reads only curated `summary.json` files with a known schema; it never serves arbitrary files.
- Responses carry a strict content security policy; the original version was read-only.
- The ETW card says "Unavailable: probe blocked, Win32 5" rather than showing a made-up number.

**Code and evidence.** `dashboard/app.py`, `static/`, `scripts/verify_m20.ps1`. Tests check page serving, 404 for bad names and traversal attempts, and rejection of POST in the read-only version.

**Viva questions.**

**1. Why bind the server to 127.0.0.1 only?**
Then only programs on this computer can reach it. A dashboard exposed to the network would be an attack surface.

**2. How does the server prevent reading other files?**
Result names are validated (no slashes, dots or links), the folder must be directly under the curated folder, and only `summary.json` with the right schema is read.

**3. Why show whiskers for the interquartile range?**
A median alone hides spread. The whiskers show where the middle half of the seeds fell, so overlap between policies is visible.

**4. Why does the dashboard show an "Unavailable" card?**
Honesty: a missing measurement is displayed as missing instead of being filled with an estimate.

**5. What is a content security policy?**
A browser rule set by the server that restricts where scripts and styles may come from. Here everything must come from the same origin, which blocks injected scripts.

---

## Part Stage A — Fewer kernel calls: scatter/gather sockets and batched completions

**What it is.** After the first complete version, an audit against the proposal found two places where the code did more work than needed. Stage A fixes both without changing behaviour.

**Key ideas.**
- **Gather send:** a batch of frames used to be copied into one big buffer before `send`. Now `WSASend` receives a list of buffers (header, payload, header, payload, ...) and sends them in one call without copying the payloads. The code tracks partial sends with a cursor over the list.
- `protocol::encode_header` encodes just the 40-byte header so the payload can stay where it is.
- **Batched completion retrieval:** when several file reads are in flight, `GetQueuedCompletionStatusEx` fetches many completions per call instead of one call per completion. Single requests still use the simpler call.

**Code and evidence.** `transport/socket_transport.cpp`, `protocol/frame.cpp`, `io/completion_port.cpp`. Three new tests; 225 of 225 passed on the author's laptop (run twice, once from a clean PowerShell). **Consequence:** the M16 to M18 socket numbers came from the old copy path, so the final evaluation is re-run and old and new socket measurements are never mixed.

**Viva questions.**

**1. What is scatter/gather I/O?**
Sending from, or receiving into, several separate memory buffers with one call, so the program does not first copy them into one contiguous block.

**2. Why does gather matter for batching?**
Batching exists to cut per-call overhead. If every batch needs a copy, part of the saving is lost. Gather keeps the call count low and avoids the copy.

**3. How is a partial send handled with several buffers?**
The call reports how many bytes were sent; the code advances a cursor across the buffer list (some buffers finished, one partly) and sends the rest. A test sends large batches through the socket to exercise this.

**4. Why was the new field in the request structure added last?**
Existing code builds these structures with positional initializers. Adding a field in the middle would silently change what the old initializers mean; adding it last keeps them valid. This actually broke the build once and was fixed.

**5. Why do the earlier benchmark results need to be re-run?**
The code path under measurement changed. Mixing results from two code versions would make comparisons meaningless, so the final evaluation is run again on the final code.

---

## Part Stage B — Contention, ablations and decision overhead

**What it is.** The proposal asked for tests under CPU and memory contention, for ablations of each JACO-X component, and for the cost of the decisions themselves. Stage B adds them.

**Key ideas.**
- **Contention helper:** `kernivex_load.exe` runs busy loops (CPU) or random walks over a private buffer (memory) in a **separate process**, started inside a Job object that kills it when the benchmark ends. It is separate so it does not distort the producer's own CPU readings or CAMO's CPU-cost estimates. Memory load is capped at 128 MiB.
- **Ablations** remove one idea at a time: A1 no prediction (use the last observed rate), A5 no migration (only settings on the current transport), A6 no hysteresis (no 5 percent margin or 3-window streak for local changes; CAMO's migration rules are kept on purpose).
- **Decision overhead:** the runtime already counted decisions and controller time; the analyzer now reports microseconds per decision.
- New profiles `ablation` (420 runs) and `contention` (270 runs); `standard` is unchanged so M18 stays comparable.

**Code and evidence.** `apps/load`, `runtime/contention.*`, `optimization/jaco.*`. 14 new tests; 239 of 239 passed. A verification run showed the helper works: P99 0.70 ms with no load, 0.74 ms under CPU load, 14.9 ms under memory load (one run each, a sanity check, not a result). A mistake of mine (the new tests were missing from the registry list) made one test fail first; it was fixed in the build file, not by weakening a test.

**Viva questions.**

**1. Why run the load in a separate process?**
In-process load would compete for the very CPU time and caches being measured and would corrupt CPU accounting. A separate process creates realistic outside interference.

**2. Why is the contention helper put in a Job object?**
So Windows kills it when the benchmark closes the job. A forgotten load generator would otherwise keep burning CPU.

**3. What does an ablation tell you?**
Remove one component and compare. If performance does not change, the component is not earning its complexity; if it gets worse, the component helps.

**4. Why does "no hysteresis" keep CAMO's cooldown?**
Hysteresis removal tests the local stability rule. Removing migration protection too could make the system thrash between transports and would test something else.

**5. Why report overhead per decision?**
An optimizer that costs more time than it saves is useless. Per-decision cost shows whether the controller itself is cheap enough.

---

## Part Stage C1 — The application comparison (RQ5) and regression tests

**What it is.** RQ5 asks whether the optimization helps a practical application. Stage C1 runs the real log-processing demo, with the same generated log, under three conventional mechanisms (static pipe, socket, shared memory), the calibrated best fixed setting, DRAB, CAMO, independent optimization and JACO-X.

**Key ideas.**
- **Equivalence first:** before comparing speed, the script checks that every variant produced the identical application result (line, severity and status counts, checksum). A faster but wrong program is not a result.
- It then reports median end-to-end time and IPC P99 and a paired bootstrap interval for the ratio treatment/baseline. A ratio below 1 favours the treatment; a verdict of "better" needs the whole interval below 1.
- **Regression tests** use counts, not times, so a busy laptop cannot fail them: batching must at least halve the producer's data-moving calls, repeated runs must not leak handles, and the demo result must be identical across mechanisms.

**Code and evidence.** `scripts/run_demo_comparison.py`, `tests/test_stage_c1.cpp`. 242 of 242 passed. A smoke run (1 seed, 20,000 lines) completed with all 8 results identical; with one seed every verdict is "inconclusive", as it should be. The full 5-seed measurement belongs to the final evaluation.

**Viva questions.**

**1. Why check result equivalence before timing?**
A mechanism that drops or alters data would look fast. Identical results prove the comparison is between equal work.

**2. Why do the regression tests count operations instead of measuring time?**
Time varies with the laptop's load; counts of calls and handles are stable, so the test fails only if the code really got worse.

**3. What do the three conventional baselines represent?**
What a programmer would use without KERNIVEX: a plain named pipe, a plain local socket and plain shared memory, each sending one message at a time.

**4. What does a ratio of 0.8 with an interval of 0.7 to 0.9 mean?**
The treatment took about 80 percent of the baseline's time in a consistent way: the interval stays below 1, so the verdict is "better".

**5. How is a resource leak detected without special tools?**
By the process handle count: after a warm-up, five more complete runs may not raise it by more than 4.

---

## Part Stage C2 — Dashboard run controls and plots

**What it is.** The dashboard gained a **Run an experiment** panel (live runs from the browser), and a plotting script draws figures with pandas and Matplotlib.

**Key ideas.**
- **Whitelist, not blacklist:** the browser can only choose from fixed lists (policy, transport, workload, contention, ablation) and bounded numbers. Nothing typed becomes a path, a file name or free command-line text, and no shell is involved.
- One run at a time (a second request is refused), a 300-second limit and a Cancel button. Failures, timeouts and failed integrity checks are shown as failed.
- Local-only protections: only 127.0.0.1/localhost host names are accepted, and a start request must carry a custom header that a web page on another site cannot send.
- Live runs are quick checks and are **not** saved as evaluation evidence.
- **Plots:** median/IQR policy bars, paired-difference forest plots (green below zero, orange above, grey if the interval includes zero), and contention and ablation figures when that data exists. Only measured values are drawn.

**Code and evidence.** `dashboard/runner.py`, `dashboard/static/views_live.js`, `scripts/plot_results.py`. 244 of 244 passed, including 10 dashboard tests and 3 plotting tests; four figures were drawn from the real M18 standard results.

**Viva questions.**

**1. Why is a whitelist safer than checking for bad input?**
You cannot list every dangerous string, but you can list every allowed value. Anything not on the list is refused.

**2. Why require a custom header on the start request?**
A malicious page in your browser can make your browser send requests to localhost, but it cannot add custom headers to a cross-site request without the server's permission, so such requests are refused.

**3. What is DNS rebinding and how is it addressed?**
A trick where a hostile website name is made to point at 127.0.0.1 so the browser talks to your local server. The server checks the Host name and refuses anything except 127.0.0.1 or localhost.

**4. Why only one run at a time?**
Two measurements at once disturb each other, and an unbounded number of runs could overload the laptop.

**5. Why must a forest plot show intervals, not just medians?**
A median difference of a few microseconds may be pure noise. The interval shows whether zero is plausible; the colour makes that visible at a glance.

---

## Part Final — Questions about the whole project

**1. In one minute, what does KERNIVEX do?**
It lets two Windows processes exchange messages over a pipe, a local socket or shared memory, batches messages, reads files with IOCP or the I/O Ring, can change transport while running without losing a message, and has ten policies from plain sending to JACO-X, which predicts load and uncertainty and optimizes the settings jointly. Everything is measured on real processes.

**2. What was the research hypothesis and what did you find?**
That joint, prediction- and uncertainty-aware optimization beats independent optimization and the best fixed configuration. In the 720-run M18 experiment it did not: JACO was never better and sometimes worse than independent, predictive JACO equalled JACO, JACO-X was better than predictive JACO in 3 of 12 cells, and JACO-X was worse than the best fixed setting in 5 of 12 and never better. RQ2 and RQ3 are not supported and RQ4 is inconclusive. The final evaluation on the final code replaces these numbers.

**3. Why do you trust your numbers?**
Every run checks order, count and checksum and is discarded if wrong; runs are sequential, shuffled and paired by seed; a separate warm-up run precedes each; the calibration used separate seeds; intervals come from a bootstrap; and no number is written into a document unless a script produced it.

**4. What could not be done and why?**
System-call and context-switch counts: kernel tracing needs administrator rights and the project forbids them (Win32 error 5 at `StartTrace`). They are labelled unavailable, not estimated.

**5. What are the main threats to validity?**
One laptop, one Windows build, power mode not recorded, background activity, a loopback-only environment, synthetic workloads except the log demo, and a hypothesis tested with five seeds. Results describe these experiments; they do not prove a general rule.

**6. How does the project guarantee no message is lost during a migration?**
Sequence numbers continue across epochs, a drain marker proves the old road is empty, the receiver confirms, commit is acknowledged, a failed attempt rolls back or fails the run, and both sides compare count and checksum at the end.

**7. Which design decision are you most likely to be challenged on?**
Running contention in a separate process (it is deliberate, to avoid distorting the measured processes' CPU accounting), and reporting a negative result (it is the measured outcome).

**8. What would you do differently with more time?**
Record the power mode, repeat on a second machine, obtain permission for an ETW trace, and test workloads where the optimizer has a larger headroom than the best fixed configuration.

**9. How did you use AI assistance and how do you ensure you understand the work?**
An AI assistant helped write and review the code and documents. The author ran every build and test, kept the evidence in `docs/development_status.md`, and is responsible for explaining it; this guide and its viva questions exist for that purpose. Disclose the assistance as your university requires.

**10. What does "verified" mean in this project?**
Built and tested on the author's own Windows laptop with the output recorded. Code that was only reviewed or compiled elsewhere is labelled unverified.

