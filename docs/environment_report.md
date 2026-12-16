# KERNIVEX — Environment Report

| Field | Value |
|---|---|
| Document | `docs/environment_report.md` |
| Date of evidence | 16 December 2026 (environment check generated 23:12:51 +06:00) |
| Evidence files | `capability_probe.txt` (standalone probe, run R1); `environment_check.txt` (first run 23:12:51, corrected script 23:39:08 +06:00); `M01_capabilities.txt` (R2, verbose), `M01_capabilities_clean.txt` (R3), `M01_capabilities.json` (R4) from `kernivex_bench.exe --probe-capabilities`; `M01_ctest.txt` (R5) — all produced on the author's laptop |
| Status | **Standalone probe and integrated `kernivex_bench` probe both VERIFIED locally (exit code 0); M01 CTest 40/40 passed.** Everything here comes from those files, except lines explicitly marked as interpretation or as the author's statement. |

---

## 1. Summary in plain English

All eight capabilities KERNIVEX needs for its core design work on this laptop: starting a child process, named pipes, loopback TCP, shared memory with events, cross-process atomic counters, the high-resolution clock, waitable timers, and overlapped I/O with completion ports. Windows I/O Rings also work, including **four reads submitted with one call**, and Windows does **not** report them as user-mode emulation. ETW tracing is **unverified**: the tools are installed, but this account is neither elevated nor in Performance Log Users, and the probe deliberately started no tracing session.

## 2. Machine and toolchain (measured)

| Item | Value | Source |
|---|---|---|
| Windows | Microsoft Windows 11 Pro, build 26300.10075 (26H2) | environment check §2; probe header |
| Processor | x64 (AMD64), 8 logical processors | probe header; environment check §2 |
| Physical memory | 7.8 GiB visible (8,425,529,344 bytes in the JSON report) | probe header; environment check §2; R4 |
| Account type | standard account, **not elevated**, not in Performance Log Users | environment check §1; probe `etw_permissions`; JSON `elevated=false` |
| PowerShell | 5.1.26100.10068 | environment check §1 |
| Visual Studio developer shell | 18.13.1, target x64, host x64 | environment check §3 |
| MSVC toolset | 14.52.37025; `cl.exe` 19.52.37032 for x64 (HostX64\x64) | environment check §3–4 |
| Compiler as seen by the probe | MSVC 19.52.37032.0, `_MSC_FULL_VER` 195237032, C++ language level 202002 (C++20) | probe header |
| Windows SDK | 10.0.26100.0 at `C:\Program Files (x86)\Windows Kits\10\` | environment check §5; probe header |
| SDK header level | newest NTDDI known to the headers `0x0A000010`; probe compiled for NTDDI `0x0A00000C` | probe header |
| CMake | 4.5.1 (`C:\Program Files\CMake\bin\cmake.exe`) | environment check §4 |
| Ninja | 1.13.2 (bundled with Visual Studio) | environment check §4 |
| Python | 3.14.3 via `py` and via the project `.venv` | environment check §4 |
| Flask | 3.1.3 (stated by the author; not printed by the check script) | author's message |
| Git | 2.56.0.windows.4 | environment check §4 |

### 2.1 What "compiler" and "SDK" mean here

- **MSVC (`cl.exe`)** compiles C++ into x64 machine code; `link.exe` combines the result into an `.exe`.
- **Windows SDK 10.0.26100.0** provides the *headers* (declarations such as `windows.h`, `ioringapi.h`) and the *import libraries* (such as `kernel32.lib`, `ws2_32.lib`) that tell the linker which system DLL implements each function.
- **NTDDI_VERSION** tells the SDK headers which Windows version to target; declarations for newer Windows versions stay hidden below that level.

### 2.2 Build correction found by the author (keep it)

With `NTDDI_VERSION=0x0A00000B`, MSVC failed to compile `ioringapi.h` from SDK 10.0.26100.0, with errors involving `FILE_WRITE_FLAGS` and `FILE_FLUSH_MODE`. With **`NTDDI_VERSION=0x0A00000C`**, configuration, compilation and linking succeeded. This value is now used by `probes/CMakeLists.txt` (author's correction) and by the root `CMakeLists.txt`. The SDK headers were not modified.

*Interpretation (not measured):* this SDK's `ioringapi.h` appears to use types that its other headers only declare at the higher NTDDI level. The exact header lines were not inspected.

## 3. Capability results — standalone probe (run R1)

Status meanings: **SUPPORTED** = exercised and behaved as documented; **UNSUPPORTED** = could not be made to work; **UNVERIFIED** = not determined by this probe.

| Check | Required | Status | Time | Evidence |
|---|---|---|---|---|
| process_creation | yes | SUPPORTED | 50.2 ms | `CreateProcessW` child (PID 12352) returned exit code 42 |
| named_pipe | yes | SUPPORTED | 31.4 ms | 4096 bytes each way with a **separate child process** (PID 18628); pipe client PID 18628 matched the child; child exit code 0 |
| loopback_socket | yes | SUPPORTED | 2.9 ms | Winsock 2.2; 4096 bytes each way over 127.0.0.1 (ephemeral port 59929); peer was 127.0.0.1; `TCP_NODELAY` set |
| shared_memory_event | yes | SUPPORTED | 56.8 ms | child opened the named mapping and events, wrote 8192 bytes visible to the parent, signalled through a named event; allocation granularity 65536 |
| interlocked | yes | SUPPORTED | (same session) | two processes × 1,000,000 `InterlockedIncrement64` at the same time on one shared counter → **2,000,000** (no lost updates); counter offset aligned to 8 and 64 bytes; view aligned to the allocation granularity; concurrent phase 26.531 ms |
| qpc | yes | SUPPORTED | 1.8 ms | frequency **10,000,000 Hz** (tick 100 ns); smallest observed step 100 ns; 0 backwards steps in 100,000 readings |
| waitable_timer | yes | SUPPORTED | 18.2 ms | high-resolution timer available; requested 1000 µs; measured min **1565.7 µs**, median **1927.25 µs**, max **2012.6 µs** (10 waits) |
| iocp_overlapped | yes | SUPPORTED | 1.0 ms | 32,768-byte overlapped write and read completed through an IOCP and matched (write was asynchronous: `write_completed_synchronously = false`); a `CancelIoEx`-cancelled operation completed through the IOCP with error **995** (`ERROR_OPERATION_ABORTED`) |
| ioring | no (optional) | SUPPORTED | 10.5 ms | see §4 |
| etw_permissions | no (optional) | UNVERIFIED | 0.1 ms | see §5 |

**Summary line from the probe:** `SUMMARY: 8/8 required checks SUPPORTED` — `RESULT: all required IPC and IOCP capabilities available (exit code 0)`.

**M01 gate (required IPC and IOCP capabilities pass): MET.**

## 3A. Capability results — integrated probe in `kernivex_bench.exe` (runs R2, R3, R4)

The library probes test the same features in a different way. The pipe, shared-memory, event and semaphore tests run inside **one** process, while R1 used a child process. All three runs reported **11/11 core supported**, ioring **supported**, exit code 0.

| Probe | R2 (verbose) | R3 (clean) | R4 (JSON) | Key facts (R2 and R4) |
|---|---|---|---|---|
| process_creation | supported | supported | supported | child exit code 42 |
| named_pipe | supported | supported | supported | 1024 bytes each way; client PID validated; second instance refused (error 231, `ERROR_PIPE_BUSY`) |
| loopback_socket | supported | supported | supported | Winsock 2.2; 4096 bytes each way; `TCP_NODELAY` set; peer 127.0.0.1 |
| shared_memory | supported | supported | supported | two views at different addresses; 64-bit Interlocked visible across views |
| named_event | supported | supported | supported | auto-reset behaviour correct |
| named_semaphore | supported | supported | supported | over-release refused (error 298, `ERROR_TOO_MANY_POSTS`) |
| qpc | supported | supported | supported | 10 MHz; 0 backwards steps; average call 29.654 ns (R2) / 15.352 ns (R4) |
| waitable_timer | supported | supported | supported | see §3B |
| overlapped_io | supported | supported | supported | 64 KiB write asynchronous; 2 independent reads in flight |
| cancel_io | supported | supported | supported | pending `ConnectNamedPipe` cancelled → 995 |
| iocp | supported | supported | supported | posted packet; 1 write + 2 concurrent reads matched to their OVERLAPPED |
| ioring (optional) | supported | supported | supported | identical facts to R1 (§4), plus set-completion-event feature true |

CTest (R5, `M01_ctest.txt`) ran each probe again in its own test process: all 40 tests passed in 2.51 s.

**Probe durations are not benchmarks.** The per-probe times (for example process_creation 43.7–75.3 ms, ioring 10.5–33.4 ms across runs) include one-off setup such as creating processes, files and rings. They vary between runs and must not be used to compare transports or I/O methods. Comparative performance is measured only by the controlled, repeated benchmarks of M08/M18.

## 3B. Timer measurements across separate runs (10 × 1000 µs requests each)

| Run | Min | Median | Max |
|---|---|---|---|
| R1 standalone | 1565.7 µs | 1927.25 µs | 2012.6 µs |
| R2 integrated, verbose | 1138.5 µs | 1566.0 µs | 2003.4 µs |
| R3 integrated, clean | not printed | 1536 µs | not printed |
| R4 integrated, JSON | 1033.7 µs | 1625.8 µs | 1837.4 µs |

Over all runs, a 1 ms request took 1.03–2.01 ms (medians 1.54–1.93 ms). The overshoot varies from run to run, so it must be **calibrated at start-up** (FR-36), not hard-coded.

## 4. Windows I/O Ring results

| Fact | Value |
|---|---|
| Compiled with `ioringapi.h` | yes |
| Functions exported by | `kernel32.dll` (resolved at run time with `GetProcAddress`) |
| Maximum I/O ring version | 400 |
| Maximum submission queue size | 65,536 |
| Maximum completion queue size | 131,072 |
| Feature flags | `0x00000002` |
| User-mode emulation (`IORING_FEATURE_UM_EMULATION`) | **false** |
| Operations reported supported by `IsIoRingOpSupported` | NOP, READ, REGISTER_FILES, REGISTER_BUFFERS, CANCEL |
| Handle kind that worked for reads | handle opened with `FILE_FLAG_OVERLAPPED` |
| One read via the ring | verified |
| **Four reads queued, submitted with ONE `SubmitIoRing` call** | **4 entries submitted, all completed, data verified** |

What this does **and does not** show:

- It shows that, on this laptop, several file reads can be submitted to the kernel's I/O ring interface with a single submission call, and that Windows does not flag the ring as user-mode emulated.
- It does **not** show any reduction in kernel system calls or CPU time. That needs attributed ETW measurements (§5) and benchmarks; until then no such claim is made.
- Only the five operation codes above were tested. **Write, flush and any other ring operations are untested and must not be assumed to work.**
- Results can differ between processes and runs (Microsoft's documentation for `QueryIoRingCapabilities` says not to store the results beyond the process lifetime), so the runtime must probe again every time it starts and keep its OVERLAPPED/IOCP fallback.

**Decision recorded (author, 16 Dec 2026):** native adaptive I/O Ring *read* submission batching becomes a planned advanced core milestone, **M10B**, after the foundational IPC and asynchronous execution milestones are stable, with a capability-dependent fallback to OVERLAPPED/IOCP. See `docs/project_spec.md` §8.

## 5. Tracing (ETW) — UNVERIFIED

| Fact | Value | Source |
|---|---|---|
| `logman.exe`, `tracerpt.exe`, `wpr.exe` | present in `C:\WINDOWS\system32` | environment check §6 |
| `xperf.exe`, `wpa.exe` (Windows Performance Toolkit) | present in `C:\Program Files (x86)\Windows Kits\10\Windows Performance Toolkit\` | environment check §6 |
| `logman query -ets` (read-only) | exit code 0 — listing allowed without elevation | environment check §6 |
| Process elevated | false | probe |
| Active member of Administrators | false | probe |
| Member of Performance Log Users | false | probe; environment check §1 |
| ETW session started | **none** (the probe never elevates) | probe |

**Status: UNVERIFIED — not unsupported.** The tools exist; whether a session can be started was not tested. Starting ETW sessions normally requires administrator rights or Performance Log Users membership, so in the current shell it is expected to be denied. This becomes an item for the ETW milestone (M19), run as a separate, explicitly elevated or appropriately authorised step.

*Correction:* the first version of the check script printed "0 trace sessions visible". That count came from a text pattern that may not match this Windows version's output, so it is **not** evidence about how many sessions exist. The updated script prints the raw output instead.

## 6. Environment-check script corrections

The first run of `scripts/check_environment.ps1` reported `ntioring_x.h` and `evntrace.h` as MISSING because it looked in only one SDK folder per header (a script error). The corrected script (run 23:39:08 +06:00) found **`ntioring_x.h` in `Include\10.0.26100.0\um`** and **`evntrace.h` in `Include\10.0.26100.0\shared`**, plus `windows.h`, `winsock2.h`, `ioringapi.h`, `sdkddkver.h`, and the x64 import libraries `kernel32.lib`, `ws2_32.lib`, `advapi32.lib`. `logman query -ets` printed an empty data-collector-set list and "The command completed successfully." without elevation.

## 7. Consequences for the design

1. **The core design stands as specified.** Every required mechanism (process lifecycle, three transports, shared-memory ring with named events, Interlocked counters, QPC timing, OVERLAPPED/IOCP, cancellation) is available without administrator rights.
2. **Timer slack must be modelled.** A 1000 µs high-resolution timer wait actually took 1034–2013 µs across four separate runs (medians 1536–1927 µs; §3B). DRAB's maximum-wait `w`, its deadline guard and JACO-X's latency model must use a *measured* timer overshoot (calibrated at start-up) rather than assuming the timer fires on time. Waits shorter than about 1 ms should not rely on the waitable timer alone. (Ten samples per run: a start-up calibration routine will measure this properly.)
3. **QPC resolution is 100 ns** (10 MHz), sufficient for per-message latency measurement at microsecond granularity.
4. **I/O Ring read batching is feasible** (M10B), but only for the tested operations, always behind a run-time probe, with OVERLAPPED/IOCP as the fallback.
5. **ETW** stays a separate capability-dependent milestone; syscall and context-switch counts remain `"unavailable"` until it succeeds.

## 8. How to reproduce

```powershell
# x64 Developer PowerShell, repository root
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\check_environment.ps1
cmake -S probes -B build-probe -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-probe -j2
.\build-probe\capability_probe.exe
```
