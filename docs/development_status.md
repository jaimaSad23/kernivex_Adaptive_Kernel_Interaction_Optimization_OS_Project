# KERNIVEX — Development Status

This file is the **official record of what is verified**. A feature moves to PASS only when the author's local Windows evidence (build output, test output, benchmark JSON) is recorded below.

Status words: **PASS** · **FAIL** · **UNSUPPORTED** (capability absent) · **UNTESTED** · **BLOCKED** · **UNVERIFIED** (written/designed, no local evidence) · **NOT STARTED**.

Last updated: 19 December 2026. M18 is the verified laptop baseline (222/222, standard 720/720 accepted). M19 native capability check recorded an access-denied blocker. M20 dashboard awaits local verification. Git checkpoints are not asserted without author confirmation.

> M01 established the build and capability probes. M02 added core utilities and the Windows API reference. M03 adds the protocol and bounded memory components. M04 adds secure session/process and control-plane infrastructure.

---

## 1. Milestone summary

The authoritative plan is `docs/project_spec.md` §8 (eight weeks, including M10B).

| Milestone | Title | Status | Evidence |
|---|---|---|---|
| M00 | Project specification | **DONE** (committed) | Author's confirmation, 16 Dec 2026 |
| M01 | Build skeleton, `--help`, x64 rejection, capability verification, initial CTest | **DONE** — locally verified, committed and pushed (author's confirmation, 17 Dec 2026; commit hash not recorded here) | §8–§9 |
| M02 | Core utilities + unit-test infrastructure + `docs/windows_api_reference.md` | **LOCALLY VERIFIED — Git commit pending** | §11, §12 |
| M03 | Frame codec, CRC-32, buffer pool, bounded queue, budget | **LOCALLY VERIFIED — Git commit not confirmed** | §13 |
| M04 | Process lifecycle, secure session, control channel | **LOCALLY VERIFIED — Git commit not confirmed** | §14 |
| M05 | Named-pipe transport (sync) | **LOCALLY VERIFIED — Git commit not confirmed** | §15.2 |
| M06 | Loopback TCP transport | **LOCALLY VERIFIED — Git commit not confirmed** | §15.2 |
| M07 | Shared-memory SPSC ring + events | **LOCALLY VERIFIED — Git commit not confirmed** | §15.2 |
| M08 | Instrumentation, workloads, static/fixed modes, JSON | **LOCALLY VERIFIED — Git commit not confirmed** | §16.1 |
| M09 | Fixed + queue-adaptive batching, grouped notifications | **LOCALLY VERIFIED — Git commit not confirmed** | §16.1 |
| M10 | OVERLAPPED/IOCP execution mode + cancellation | **LOCALLY VERIFIED — Git commit not confirmed** | §17 |
| M10B | Adaptive I/O Ring **read** submission batching (file-read stage), probe + OVERLAPPED/IOCP fallback | **LOCALLY VERIFIED — Git commit not confirmed** | §17 |
| M11 | Log-processing demo | **LOCALLY VERIFIED — Git commit not confirmed** | §18.2 |
| M12 | DRAB (uses measured timer overshoot) | **LOCALLY VERIFIED — Git commit not confirmed** | §18.2 |
| M13 | Migration protocol + threshold-migration | **LOCALLY VERIFIED — Git commit not confirmed** | §19.2 |
| M14 | CAMO | **LOCALLY VERIFIED — Git commit not confirmed** | §20.1 |
| M15 | Calibration, forecaster, uncertainty | **LOCALLY VERIFIED** | §21.1 |
| M16 | Independent policies, reactive and predictive JACO | **LOCALLY VERIFIED** | §22.1 |
| M17 | JACO-X + depth/notification ablations | **LOCALLY VERIFIED** | §23.1 |
| M18 | Benchmark runner + analyzer + curated results | **LOCALLY VERIFIED** | §24 |
| M19 | ETW verification (capability-dependent) | **COMPLETE — documented capability blocker (Win32 5)** | tools/etw/README.md |
| M20 | Dashboard | Implemented, native visual verification pending | dashboard/README.md |
| M21 | Full evaluation, final docs, viva preparation | NOT STARTED | — |

## 2. M01 deliverables

| File(s) | Status |
|---|---|
| `CMakeLists.txt`, `cmake/build_info.hpp.in`, `cmake/run_cli_test.cmake` | **PASS** — configured and built with MSVC 19.52 x64 + Ninja; `NTDDI_VERSION=0x0A00000C` |
| `include/kernivex/**`, `src/**` (core helpers + library capability probes) | **PASS** — compiled; probes 11/11 core supported |
| `apps/bench/main.cpp` → `kernivex_bench.exe` | **PASS** — `--help`, `--version`, `--probe-capabilities [--json] [--verbose]`, rejection of unknown/planned options (CTest `cli_bench_*`) |
| `apps/demo/main.cpp` → `kernivex_demo.exe` | **PASS** — `--help`, `--version`, rejection of other options (CTest `cli_demo_*`). The demo itself is NOT STARTED (M11). |
| `tests/**` → `kernivex_tests.exe` | **PASS** — 40/40 CTest tests |
| `probes/CMakeLists.txt`, `probes/capability_probe.cpp` → `capability_probe.exe` | **PASS** — standalone build (`build-probe`) and inside the root build (CTest `standalone_capability_probe`) |
| `scripts/check_environment.ps1` | **PASS** — corrected version ran; all required SDK headers and x64 import libraries found |
| `docs/environment_report.md` | Updated with all M01 measurements |

## 3. Requirement verification records

Detailed table: `docs/requirements.md` §5. Summary: **PASS (M01 scope)** — NFR-01, NFR-02, NFR-03 (capability probes only), NFR-15 (capability JSON only); **PARTIAL** — FR-74 (help, version and rejection of unknown and not-yet-implemented options are verified; the benchmark options themselves are not implemented); all other requirements **UNVERIFIED / NOT STARTED**.

## 4. Environment (author's local evidence, 16 Dec 2026)

| Item | Value |
|---|---|
| Windows | Windows 11 Pro 26H2, build 26300.10075 |
| Hardware | x64, 8 logical processors, 7.8 GiB physical memory (8,425,529,344 bytes) |
| Account type | standard (non-administrator), not elevated, not in Performance Log Users |
| Visual Studio | Developer PowerShell 18.13.1, host x64, target x64; MSVC toolset 14.52.37025 |
| Compiler | MSVC 19.52.37032 for x64 |
| Windows SDK | 10.0.26100.0 (all required headers and x64 import libraries found) |
| Build tools | CMake 4.5.1, Ninja 1.13.2 |
| Python | 3.14.3 in the project `.venv`; Flask 3.1.3 (stated by the author) |
| Tracing tools | logman, tracerpt, wpr, xperf, wpa present (ETW itself UNVERIFIED) |

## 5. Questions and decisions

| # | Item | Status |
|---|---|---|
| Q1 | Course code | RESOLVED: CSE323 |
| Q2 | Windows build | RESOLVED: 26300.10075 |
| Q3 | Faculty requirement for genuine multi-operation kernel submission batching | **OPEN** — evidence: 4 reads in one `SubmitIoRing` call, no user-mode emulation flag, confirmed in two separate programs. M10B is planned either way. |
| Q4 | Algorithm names | RESOLVED: DRAB = Deadline and Resource-Aware Adaptive Batching; CAMO = Cost-Aware Migration Optimization; JACO-X = Predictive Joint Adaptive Communication Optimization |
| Q5 | Repository license | DEFERRED |
| D1 | Bench options given directly (no `benchmark` sub-command) | ACCEPTED |
| D2 | 40-byte header; maximum payload 16 344 bytes | ACCEPTED |
| D3 | `windows_api_reference.md` in M02 | ACCEPTED |
| D4 | One Python 3.14 `.venv` | ACCEPTED (exists) |
| D5 | x64 developer environment only; CMake rejects non-x64 | ACCEPTED (guard implemented; rejection path itself not exercised locally — see §7) |
| D6 | M00 v2 spec + roadmap authoritative | ACCEPTED |
| D7 | `NTDDI_VERSION=0x0A00000C` in every build configuration | ACCEPTED, VERIFIED |
| D8 | M10B adaptive I/O Ring read batching with fallback | ACCEPTED (planned) |
| D9 | Model measured timer overshoot in deadline-aware batching | ACCEPTED |
| D10 | ETW = UNVERIFIED (not unsupported), deferred to M19 | ACCEPTED |

## 6. Corrections required before runtime integration (asynchronous I/O cleanup)

The M01 probes are short diagnostic programs. In rare failure paths they use simplifications that are **acceptable for a probe but not for the runtime**. None of these paths ran in the verified executions (every operation completed normally), but they must be replaced in M02/M10 by an owned operation registry that tracks every submitted operation until its completion is retired (architecture.md invariants IO-I1/IO-I2).

| # | Location | Limitation | Runtime correction |
|---|---|---|---|
| L1 | `src/telemetry/probe_async.cpp`, `src/telemetry/probe_ioring.cpp`, `probes/capability_probe.cpp` | If an operation still has not completed after `CancelIoEx` and a bounded wait, its OVERLAPPED/buffer (and for rings, the ring handle and file handle) is **deliberately leaked** rather than freed. Safe against memory corruption, but it leaks memory and handles and may leave a temporary file behind. | Owned operation table; shutdown waits for every completion; leaks reported as errors and counted. |
| L2 | IOCP probes (`probe_iocp`, `check_iocp_overlapped`) | When a dequeued completion packet does not match the expected OVERLAPPED, the probe reports failure and returns; another operation could in theory still be pending when its memory is freed. It leaks only when the wait *timed out*. | Dispatch every packet by completion key/OVERLAPPED to its owner; never free an operation that has not been retired. |
| L3 | `wait_or_cancel` / `wait_operation` helpers | After a timeout followed by successful cancellation, the original timeout code is reported, not the final completion status. | Record both the cancel request and the final completion status. |
| L4 | I/O ring helper (`submit_reads`, `run_reads`) | If `BuildIoRingReadFile` fails part-way through a batch, already-built but unsubmitted entries stay in the submission queue; the probe relies on closing the ring. | Track built entries; submit or discard them explicitly before reusing buffers or the ring. |
| L5 | Child-process probes | On timeout the probe calls `TerminateProcess` on **its own** child. | The runtime uses the cooperative SHUTDOWN protocol first (FR-04); termination stays a bounded last resort for the child it created. |
| L6 | Probes run synchronously, one after another, on one thread | No concurrency between I/O completion threads and application threads was exercised. | Covered by M04–M10 integration and stress tests. |

## 7. Known limitations and things not verified

- **ETW: UNVERIFIED.** No tracing session was started; the account is neither elevated nor in Performance Log Users. Deferred to M19. NT system-call and context-switch counts remain `"unavailable"`.
- **No kernel system-call reduction is claimed.** The I/O ring results show that four reads can be submitted with one `SubmitIoRing` call; they do not measure system calls, CPU time or speed.
- **I/O ring operations:** only NOP, READ, REGISTER_FILES, REGISTER_BUFFERS and CANCEL were reported supported. Write, flush and others are **untested and must not be assumed**.
- **Probe durations are not benchmarks.** The milliseconds shown per probe include one-off setup work (process creation, file creation, ring creation), vary from run to run, and must not be used to compare transports or I/O methods. Comparative measurements start in M08/M18 with repeated, controlled benchmarks.
- **Non-x64 rejection:** the CMake and compile-time guards exist and the x64 build passed, but configuring from an x86 shell was not exercised locally (optional negative check).
- **Timers overshoot:** 1 ms waitable-timer requests took about 1.0–2.0 ms (§9.3).

## 8. M01 verification results (author's evidence files, 16 Dec 2026)

| # | Check | Result | Evidence |
|---|---|---|---|
| V1 | Root configure in x64 shell | **PASS** | author's report |
| V2 | Build with `--parallel 2` → `kernivex_bench.exe`, `kernivex_demo.exe`, `kernivex_tests.exe`, `capability_probe.exe` | **PASS** — exit code 0; author reports 49 build steps | author's report |
| V3 | `ctest --test-dir build --output-on-failure` | **PASS — 40/40 passed, 0 failed, 2.51 s total** | `M01_ctest.txt` |
| V4 | `kernivex_bench.exe --help` | **PASS** | CTest `cli_bench_help`, `cli_bench_help_short`; author's report |
| V5 | `kernivex_demo.exe --help` | **PASS** | CTest `cli_demo_help`; author's report |
| V6 | `kernivex_bench.exe --probe-capabilities` (verbose and clean runs) | **PASS — 11/11 core supported, ioring supported, exit code 0** | `M01_capabilities.txt`, `M01_capabilities_clean.txt` |
| V7 | `kernivex_bench.exe --probe-capabilities --json` | **PASS** — one JSON document, schema `kernivex.capabilities.v1`, `core_total=11`, `core_supported=11`, `core_all_supported=true`, `ioring_optional_status="supported"`, `target_architecture="x64"`, `elevated=false`; parsed by `ConvertFrom-Json` (author's report) and by CTest `cli_bench_probe_json` | `M01_capabilities.json`, `M01_ctest.txt` |
| V8 | Corrected `scripts/check_environment.ps1` | **PASS** — `ntioring_x.h` found in `um`, `evntrace.h` in `shared`; `logman query -ets` allowed without elevation | `environment_check.txt` (23:39:08 +06:00) |

CTest label totals (from `M01_ctest.txt`): capability 14 tests, cli 15, unit 11, optional 1, standalone 1. The label counts overlap: `probe_ioring_optional` is labelled both capability and optional, and `standalone_capability_probe` is labelled both capability and standalone. 40 distinct tests in total.

## 9. Measurements, kept separate by execution

### 9.1 Separate program executions

| Run | Program | File |
|---|---|---|
| R1 | `build-probe\capability_probe.exe` (standalone) | `capability_probe.txt` — the same run reported earlier on 16 Dec 2026 (identical PIDs and timings) |
| R2 | `build\kernivex_bench.exe --probe-capabilities --verbose` | `M01_capabilities.txt` |
| R3 | `build\kernivex_bench.exe --probe-capabilities` | `M01_capabilities_clean.txt` |
| R4 | `build\kernivex_bench.exe --probe-capabilities --json` | `M01_capabilities.json` |
| R5 | CTest (each probe again, in separate test processes) | `M01_ctest.txt` (test durations only) |

### 9.2 High-resolution clock

| Run | Frequency | Backwards steps | Smallest step | Average QPC call |
|---|---|---|---|---|
| R1 | 10,000,000 Hz | 0 | 100 ns | not measured |
| R2 | 10,000,000 Hz | 0 | 100 ns | 29.654 ns |
| R4 | 10,000,000 Hz | 0 | 100 ns | 15.352 ns |

### 9.3 Waitable timer (10 requests of 1000 µs each)

| Run | High resolution | Min | Median | Max |
|---|---|---|---|---|
| R1 | yes | 1565.7 µs | 1927.25 µs | 2012.6 µs |
| R2 | yes | 1138.5 µs | 1566.0 µs | 2003.4 µs |
| R3 | yes | (not printed) | 1536 µs | (not printed) |
| R4 | yes | 1033.7 µs | 1625.8 µs | 1837.4 µs |

Across runs, a 1000 µs request took between 1033.7 and 2012.6 µs; the median ranged from 1536 to 1927 µs. Only 10 samples per run were taken: these are characterisation numbers, not a calibrated model. FR-36 requires calibration at start-up.

### 9.4 I/O ring (identical facts in R1, R2, R4)

Exported by `kernel32.dll`; max version 400; submission queue up to 65,536; completion queue up to 131,072; feature flags `0x2`, which means user-mode emulation false and the set-completion-event feature true (the latter printed by R2/R4); NOP, READ, REGISTER_FILES, REGISTER_BUFFERS, CANCEL reported supported; reads worked with an overlapped handle; **4 reads submitted in one `SubmitIoRing` call and verified**.

## 10. Evidence log

| Date | Milestone | Evidence summary | Result |
|---|---|---|---|
| 16 Dec 2026 | M00 | Specification reviewed, accepted and committed | DONE |
| 16 Dec 2026 | M01 | x86 shell corrected to x64 (`cl` 19.52.37032 for x64) | Toolchain PASS |
| 16 Dec 2026 | M01 | `NTDDI_VERSION=0x0A00000B` broke `ioringapi.h`; author corrected to `0x0A00000C` | Correction VERIFIED |
| 16 Dec 2026 | M01 | Standalone probe R1: 8/8 required SUPPORTED, ioring SUPPORTED, ETW UNVERIFIED, exit 0 | PASS |
| 16 Dec 2026 | M01 | First M01 patch (used `0x0A00000B`) superseded by v2 before any local build | Superseded |
| 16 Dec 2026 | M01 | M01 v2: configure + build exit 0; CTest 40/40; bench/demo `--help`; integrated probe 11/11 (R2–R4); corrected environment check | **LOCALLY VERIFIED** |
| 17 Dec 2026 | M01 | Author confirms M00 and M01 committed and pushed with GitHub Desktop; supplied `kernivex_M01_verified_source.zip` (36 files, no `docs/` folder) as the authoritative source | M01 DONE |
| 17 Dec 2026 | M02 | M02 patch delivered (core utilities, ownership foundation, 37 new tests → 77 total, Windows API reference); MinGW sandbox build and native Linux run of 26 pure-logic tests only (not Windows evidence) | superseded by the row below |
| 17 Dec 2026 | M02 | Author's Windows run: configure/build OK (54/54 steps), CTest 77/77 passed, 37/37 `m02` tests passed twice, bench/demo help and version OK, probes 11/11 and 8/8 | PASS |

## 11. M02 — core utilities, test infrastructure, Windows API reference

**Status: LOCALLY VERIFIED (author's Windows evidence, 17 Dec 2026) — Git commit pending.** Evidence is in §12.

### 11.1 Deliverables

| Component | Files | What it provides |
|---|---|---|
| RAII owners (strengthened) | `include/kernivex/core/handle.hpp` | `UniqueHandle`, `MappedView`: move-only, self-reset protection, `close_checked()`, `put()`, `swap()`, documented ownership rules |
| Winsock owners (new) | `include/kernivex/core/socket.hpp` | `UniqueSocket` (closesocket), `WinsockSession` (WSAStartup/WSACleanup pairing) |
| QPC clock (new) | `include/kernivex/core/clock.hpp`, `src/core/clock.cpp` | cached frequency, signed tick arithmetic, overflow-checked conversions (ns/us/ms), `Stopwatch` |
| Structured errors (new) | `include/kernivex/core/error.hpp`, `src/core/error.cpp` | Win32 / Winsock / HRESULT / KERNIVEX domains, original code kept, immediate last-error capture, exit codes, `Result<T>` |
| CLI parser (extended) | `include/kernivex/core/cli.hpp`, `src/core/cli.cpp` | flags, aliases, string and integer values with bounds, missing/invalid/overflow detection, duplicate policy, conflicts, planned options; `parse_flags` kept as a wrapper |
| JSON writer (hardened) | `include/kernivex/core/json_writer.hpp`, `src/core/json_writer.cpp` | invalid-state detection, `complete()`, locale-independent `std::to_chars` numbers; schema unchanged |
| Logging (new) | `include/kernivex/core/log.hpp`, `src/core/log.cpp` | levels, stderr only, one sanitized line per message, 1024-byte cap, thread-safe, no accumulation, test sink |
| Async ownership foundation (new) | `include/kernivex/io/overlapped_op.hpp`, `src/io/overlapped_op.cpp` | `OverlappedOperation` lifecycle with checked transitions; `OperationRegistry` with OVERLAPPED→owner lookup, refusal to free in-flight operations, bounded shutdown with quarantine |
| Tests | `tests/test_m02_*.cpp`, `tests/test_main.cpp`, `tests/CMakeLists.txt` | 37 new CTest tests (77 total); QPC ping-pong child role |
| Documentation | `docs/windows_api_reference.md` (new) and updates | API reference with verified Microsoft Learn links |
| Build | `CMakeLists.txt` | version 0.2.0, milestone M02, new sources, `ws2_32` public; `NTDDI_VERSION=0x0A00000C` unchanged |

Not changed (verified M01 behaviour kept): `apps/`, `src/telemetry/`, `probes/`, `cmake/`, `scripts/`, `tests/test_unit.cpp`, `tests/test_probes.cpp`, `tests/test_framework.hpp`. The help text still says "Available now (M01)"; the features it lists were introduced in M01.

### 11.2 Design decisions (M02)

| # | Decision |
|---|---|
| D11 | Owners are move-only; `reset()` to the currently owned value is a no-op; destructors never throw; `close_checked()` reports close failures. |
| D12 | Clock durations are signed `int64`; conversions split ticks into quotient and remainder and return `std::nullopt` on overflow or invalid frequency; valid frequencies 1..9,223,372,036 Hz; results truncate toward zero. |
| D13 | Errors keep their domain: HRESULT is never stored as a Win32 code. `Error::last_win32/last_winsock` take `const char*` so the code is read before any allocation. |
| D14 | CLI: every option at most once (duplicates rejected, including flags: a behaviour change from M01, where a repeated flag was accepted); `--name value` or `--name=value`; a value may not start with `--`; single-dash values only if numeric. |
| D15 | JSON writer: the first rule violation is recorded, later calls are ignored, `complete()` is false; numbers via `std::to_chars` (3 decimals for doubles, NaN/inf → null as in M01). |
| D16 | Logging: stderr only, default level Warning, one line per message, 1024-byte message cap, no personal information. |
| D17 | Async ownership: a cancel request is recorded separately from the final completion; in-flight operations are never freed; at a shutdown deadline they are quarantined (deliberately leaked, counted, logged). |
| D18 | Version 0.2.0 / milestone M02 (CLI version tests updated to match, same strictness). |

### 11.3 Asynchronous cleanup limitations L1–L6 after M02

| # | Limitation (from §6) | M02 status | Remaining work |
|---|---|---|---|
| L1 | Probes leak never-completing operations | **Foundation available**: `OperationRegistry` quarantines with counting and logging. The M01 probes are **unchanged** and still use their own leak paths. | Adopt in runtime code: M04 (control channel), M10 (IOCP engine) |
| L2 | IOCP probe may free an operation when a different packet arrives | **Foundation available**: `OperationRegistry::find()` maps each OVERLAPPED to its owner; unknown packets return nullptr | Packet dispatch in the IOCP engine: M10 |
| L3 | Cancel request vs final status conflated | **Addressed in the new abstraction**: `cancel_error()` and `completion_error()` are separate (tested with a real pending operation). Probes unchanged. | Use in M10 |
| L4 | I/O ring built-but-unsubmitted entries | **Not addressed** | M10B |
| L5 | Child processes terminated on timeout | **Not addressed** (the M02 ping-pong test also terminates its own child only after a bounded wait) | Cooperative shutdown: M04 |
| L6 | No concurrent completion threads exercised | **Not addressed** (`OverlappedOperation` is single-threaded by design in M02; `OperationRegistry` is internally locked) | M04–M10 |

### 11.4 New tests (37) — expected CTest total **77**

- **unit;m02 (25):** `unit_handle_move_transfers_ownership`, `unit_handle_empty_and_invalid_values`, `unit_handle_reset_to_same_value_is_noop`, `unit_clock_conversions_exact`, `unit_clock_negative_and_truncation`, `unit_clock_overflow_and_invalid_frequency`, `unit_error_win32_and_winsock`, `unit_error_hresult_kept_separate`, `unit_error_exit_codes_and_result`, `unit_cli_string_and_integer_values`, `unit_cli_integer_bounds_and_overflow`, `unit_cli_missing_and_invalid_values`, `unit_cli_duplicate_conflict_and_positional`, `unit_cli_legacy_flags_behaviour_kept`, `unit_json_invalid_state_transitions`, `unit_json_completion_validation`, `unit_json_numbers_nesting_and_escaping`, `unit_log_format_and_sanitize`, `unit_log_level_filtering_and_sink`, `unit_log_thread_safety`, `unit_op_valid_lifecycle`, `unit_op_invalid_transitions_and_duplicates`, `unit_op_cancel_is_not_retirement`, `unit_registry_lookup_release_and_capacity`, `unit_registry_shutdown_quarantines_in_flight`
- **os;m02 (10):** `os_handle_close_destroys_named_event`, `os_handle_release_keeps_object_open`, `os_handle_count_returns_to_baseline`, `os_mapped_view_unmaps_memory`, `os_socket_close_and_winsock_session`, `os_clock_frequency_and_monotonic`, `os_qpc_cross_process_ping_pong`, `os_error_last_error_captured_immediately`, `os_op_real_cancel_of_pending_connect`, `os_op_real_overlapped_file_read`
- **cli;m02 (2):** `cli_bench_duplicate_option`, `cli_demo_duplicate_option`
- **Changed M01 tests (same strictness):** `cli_bench_version` and `cli_demo_version` now expect `0.2.0 (milestone M02`; `unit_test_list_matches` now also checks the 35 new C++ test names.

### 11.5 Sandbox checks (NOT Windows evidence)

| Check | Result |
|---|---|
| MinGW-w64 GCC 13 cross-build of the whole tree (MSVC-only lines removed in a copy), `-Wall -Wextra -Wpedantic -Wshadow` | builds, no warnings; `ctest -N` lists 77 tests |
| Native Linux run (with a stand-in for the Windows clock and event calls) of the pure-logic tests: 5 M02 CLI, 3 clock arithmetic, 3 JSON, 3 logging, 5 operation-lifecycle tests, and the 7 M01 JSON/CLI unit tests | 26/26 passed |
| Any test touching real Windows objects (`os_*`, capability, cli) | not run (no Windows; Wine unusable in the sandbox) |

### 11.6 M02 verification checklist (filled from the author's local output, 17 Dec 2026)

| # | Check | Expected | Status |
|---|---|---|---|
| W1 | Configure | "KERNIVEX 0.2.0 (M02) ... target x64" | PASS: MSVC 19.52.37032.0, x64, Release, Ninja, SDK 10.0.26100.0 |
| W2 | Build with 2 jobs | exit code 0; warnings listed | PASS: 54/54 steps linked `kernivex_tests.exe`; no warning text appears in the pasted terminal output; **no build log file was captured**, so "zero warnings" is not formally recorded |
| W3 | `ctest --test-dir build --output-on-failure` | 77 tests, 0 failed | PASS: 77/77, total 4.18 s, exit code 0 (`M02_ctest.txt`) |
| W4 | `ctest -L m02` | 37 tests, 0 failed | PASS: 37/37 in two separate runs (1.09 s and 1.46 s) |
| W5 | `os_qpc_cross_process_ping_pong` output | 200 rounds ordered (exact + within 1 tick), child exit code 0 | PASS as a CTest test (0.06 s and 0.09 s). The verbose (`-V`) output was **not** captured, so how many rounds needed the 1-tick tolerance is not recorded |
| W6 | bench/demo `--help`, `--version`, unknown/planned/duplicate options | exit 0 / 0 / 2 / 2 / 2 | PASS for help and version (output shown, version string "0.2.0 (milestone M02"); unknown/planned/duplicate options are covered by the passing CTest tests `cli_*_unknown_option`, `cli_*_planned_option`, `cli_*_duplicate_option` (exit codes were not run by hand) |
| W7 | `kernivex_bench --probe-capabilities` and `build\capability_probe.exe` | 11/11 and 8/8 (no regression) | PASS: 11/11 and 8/8; I/O ring: 4 reads in one `SubmitIoRing`, user-mode emulation false; ETW UNVERIFIED |

## 12. M02 local evidence and remaining limitations

### 12.1 Evidence (author, 17 Dec 2026; files `M02_ctest.txt`, `M02_capabilities.txt`)

| Item | Result |
|---|---|
| Configure | KERNIVEX 0.2.0 (M02), MSVC 19.52.37032.0, x64, Release, Ninja |
| Build | 54/54 steps, 2 jobs |
| CTest, all | 100% passed, 77/77, 4.18 s real time, exit code 0 |
| Labels (all run) | capability 14, cli 17, m02 37, optional 1, os 10, standalone 1, unit 36 |
| M01 tests retained | the 40 M01 tests (including the 2 version tests, updated to 0.2.0) passed |
| `ctest -L m02` | 37/37, run twice |
| Bench/demo | `--help` and `--version` print 0.2.0 / M02 |
| Integrated probe | 11/11 supported; I/O ring supported (1 read, then 4 reads in one `SubmitIoRing`; user-mode emulation: no) |
| Standalone probe | 8/8 required supported; I/O ring supported; ETW **UNVERIFIED** (not elevated, not in Performance Log Users) |
| Timer overshoot, this run | integrated probe: ten 1000 µs waits, median 1561 µs; standalone: min 1053.7 µs, median 1556.75 µs, max 1599.5 µs. These are capability measurements, **not** performance benchmarks |

Not recorded by this evidence: build warnings (no log captured), per-round ping-pong statistics, exit codes of manual unknown/planned/duplicate-option runs (covered by CTest instead).

### 12.2 Remaining asynchronous resource-lifetime limitations (for future resolution)

| # | Limitation | Where it still applies | Planned resolution |
|---|---|---|---|
| L1 | Operations that never complete are leaked by the M01 probes (their own ad-hoc paths) | `src/telemetry/probe_*.cpp`, `probes/capability_probe.cpp` (unchanged) | M04 uses single-owner event retirement and fatal fail-closed teardown (§14), not registry quarantine; M10 must use a safe multi-operation registry. Probes remain diagnostic only. |
| L2 | IOCP probe may free an operation when an unexpected packet arrives | IOCP probes (unchanged) | M10 dispatches every packet through `OperationRegistry::find()` |
| L3 | Cancel request vs final status conflated | **Resolved in `OverlappedOperation`** (verified by `unit_op_cancel_is_not_retirement` and `os_op_real_cancel_of_pending_connect`). Probes unchanged. | Use the abstraction in M10 |
| L4 | I/O ring entries built but not yet submitted when a batch fails | I/O ring probes | M10B |
| L5 | Child processes are terminated with `TerminateProcess` after a bounded wait (also in the M02 ping-pong test) | probes, M02 test | Cooperative SHUTDOWN protocol: M04 |
| L6 | No concurrent completion-thread test | `OverlappedOperation` is single-owner by design | M04–M10 |
| L7 | Quarantined operations are deliberately leaked (counted and logged) until process exit | `OperationRegistry::shutdown` | Accepted design: safe over reusable. Revisit only if a run needs to reuse the process after quarantine |
| L8 | `OperationRegistry` is verified with real overlapped file reads and one cancelled pipe connect, not with sockets, shared-memory events or I/O ring entries | tests | M06, M07, M10, M10B |
| L9 | M02 handle/socket owners are not yet applied inside the M01 telemetry probes | probes | Not planned; runtime code from M04 onwards uses them |

### 12.3 M02 commit

Commit **pending** (author to commit M02 finalization after reviewing this patch). No commit hash is recorded here.

## 13. M03 - framing and bounded message storage

Version 0.3.0. Author verification pending. The M02 laptop baseline remains 77/77, 11/11 integrated capabilities and 8/8 standalone capabilities. M10B stays on the roadmap. ETW remains unverified.

| Area | Implementation and contract |
|---|---|
| Wire format | `protocol/frame.hpp` follows architecture section 4. Fields are explicitly encoded little-endian. DATA through END_OF_STREAM use IDs 1 through 4. HELLO through ERROR use consecutive IDs 0x0100 through 0x010D in the order in the architecture. M03 assigns these numeric IDs because the specification names the types without numbering them. All v1 flag bits are reserved. |
| Validation | The full decoder accepts exactly one 40-to-16,384-byte frame. It checks the declared channel, reserved fields, length and payload CRC-32/IEEE. A peer protocol error carries the existing integrity exit code 3. The raw decoder validates individual frames. The stream parser additionally enforces data order and the caller's committed epoch. |
| Streaming | Feed arbitrary fragments and use the returned consumed count to advance through concatenated frames. Each call emits at most one frame. The parser owns one pool slot. Its returned payload view lasts until the next feed or parser destruction. Malformed input latches a terminal error. Call finish() at EOF to detect truncation. |
| Sequence | Keep one SequenceIds per producer stream. Assign one ID per admitted logical message and reuse it when retrying. Keep one DataOrder per receiving session, including across committed epoch changes. DATA starts at 1. DRAIN_MARK carries the last accepted sequence. Control payload interpretation belongs to its later protocol owner. |
| Pool and budget | Share one Budget per process (32 MiB default). Frame and batch pools reserve their full slab before VirtualAlloc. Current and peak count reserved application-buffer bytes. Queue descriptors, free-slot indices, allocator overhead, private bytes and working set are separate. Budget exhaustion rejects pool creation before any slab is allocated. Steady-state acquisition and release use a fixed free list. The last lease keeps both pages and the reservation alive after the pool facade is destroyed. |
| Queue and shutdown | Both queue directions can use BoundedQueue (4,096 descriptors by default). A full queue or empty pool returns would_block immediately or timeout at the supplied steady-clock deadline. A failed push keeps the caller's lease. Close wakes waiters and lets consumers drain the queue. Call close and join workers before destroying the queue or pool facade. M03 submits no asynchronous I/O. A future operation owner must hold its lease through completion retirement. |
| Tests | 21 new CTest cases, 98 total with the standard options. Includes independent wire and CRC vectors, all 16,385 splits of a maximum frame, truncated EOF, wrong channel, sequence and epoch, moved leases, timeout, queue drain, 100,000 frames through two producers and four workers repeatedly sharing two slots. Each M03 case has a 30-second CTest timeout. |

M03 uses the existing C++20/MSVC x64 build, Windows SDK, M02 Result/Error and CTest harness. No package installation is required. Transport reads/writes, process lifecycle and control handshakes await later milestones. The probe cleanup limitations in section 12.2 still apply.

Managed workspace verification (17 December 2026). MSVC 19.52.37032 x64, SDK 10.0.26100.0, CMake 4.5.1, Ninja Release, two build jobs. All 21 M03 tests passed on three consecutive executions per case. The complete suite passed 96/98. The standalone child pipe connection timed out (Windows 258) and the M02 socket-close test terminated with invalid-handle status (0xC0000008 in the original M02 executable). Both failures also occurred with the original M02 executables in this workspace. The cause of the environment difference is unconfirmed. Preserve both tests. See the author's actual results immediately below.


### 13.1 Author's actual Windows verification (17 December 2026)

Source patch SHA-256: `63610e87f897213141ab006447b8db02beb10894bd865ca1bae983f8bae3f2d2`. The author's PowerShell verified this checksum before extraction. MSVC 19.52.37032.0 x64, SDK 10.0.26100.0, CMake/Ninja Release. Configuration succeeded; build completed 83/83 steps. All 21 M03 CTest cases passed three consecutive executions per case (4.90 s total). The complete CTest suite passed **98/98** (7.25 s, zero failures), including the 77 prior tests and both cases that failed in the managed workspace. The managed-workspace cause is not established. M03 is locally verified. Commit/push not confirmed in the provided evidence. ETW remains unverified; no performance or syscall-reduction result is claimed.

## 14. M04 — process lifecycle and independent control channel

Implementation files: `include/kernivex/process/{identity,child_process,control_channel,session}.hpp`, `src/process/{identity,child_process,control_channel,session}.cpp`, `apps/consumer/main.cpp`. New internal `kernivex_consumer.exe` starts only with the public 128-bit session identifier. Production child has no test-fault switches.

- Secure ID and independent token: two BCryptGenRandom calls, lowercase 32-digit ID; protected current-user-only DACL; first-instance and remote-client rejection; producer validates child PID before sending the token. The same Windows user remains a trust boundary, not a hostile-user sandbox. Token is not in command line or logs. See architecture §4/§5/§10 and the M04 wire appendix.
- CreateProcessW uses an explicit absolute executable path, quoted executable/ID, no inherited handles, suspended creation, private kill-on-close job, then resumes the child. Job assignment failure aborts startup (no fallback to an unsupervised child); restrictive host jobs can therefore be a reported blocker.
- HELLO/HELLO_ACK authenticate session identity, token and existing header version. Control sequence starts at 1 per direction and is strictly monotonic, distinct from DATA sequencing. Both use epoch 1 in M04. No production data sent. READY -> DRAINING is a documented control-only zero-data shutdown; later runtime must drain its data plane and use committed epoch before calling shutdown.
- Control channel uses one 16 KiB budgeted M03 buffer per endpoint and a single owner/thread, event-based OVERLAPPED byte transfers, exact read/write loops, absolute deadlines and strict frame validation. Receive views borrow the slot until the next channel operation; copy any needed content before reuse. No blocking FlushFileBuffers. No IOCP association for this handle. Partial/failed frames close the channel. Budget charge lasts until channel destruction. Security-descriptor and object metadata are bounded separately from the application-buffer ledger.
- Cancellation uses CancelIoEx followed by a dedicated event wait and GetOverlappedResult; no stack OVERLAPPED or buffer is released while pending. If retirement cannot be proved within 2 s, terminate this run without unwinding the operation; kill-on-close job protects the owned consumer. This intentionally sacrifices run availability, not buffer safety. The exceptional process-fatal path is not locally tested. This single-owner event path is separate from M02's multi-operation registry; M10 must still resolve completion-dispatch lifetime and concurrent cancellation limitations. Existing probes remain unchanged.
- Cooperative SHUTDOWN/ACK, bounded wait for child exit, then close. Failure closes the channel and terminates only the owned child, waits up to 2 s, with an additional bounded destructor/job fallback if necessary. Unexpected peer exit is a runtime error; protocol failures exit 3; deadline expiry exit 4. Windows scheduling/process creation and driver teardown are not hard real-time guarantees.

### 14.1 Verification gate (pending)

Expected CTest count **118 = 98 existing + 20 M04** with standard options. Tests include actual process creation/handshake/shutdown, identity and DACL, first instance, wrong PID/token, bad version/CRC/sequence, fragmented control frames, bounded connection/read cancellation, ignored shutdown, unexpected exit, repeated sessions and budget recovery. The test-only fault child is dispatched exclusively by `kernivex_tests.exe`. All M04 tests have a 60-second CTest timeout. M01–M03 test behavior preserved; version regexes updated to 0.4.0 (M04). Run M04 label three times then full suite. Local MSVC compilation and native execution are **PENDING**; do not mark FR-01–05 PASS until actual results. No M05+ production transport or benchmark implemented.


### 14.2 Author's local verification (17 December 2026)

Author's submitted terminal log (`Pasted text(3).txt`): Release MSVC 19.52.37032.0 x64, Windows SDK 10.0.26100.0; configuration successful; 32/32 incremental compilation steps; 20/20 M04 tests passed three executions each (15.19 s); complete regression suite **118/118 passed** (11.06 s); final exit code 0. This includes M04 real child startup/shutdown, wrong token and foreign PID, DACL, malformed control frames, connection/read cancellation, timeout and failure handling, repeated sessions and budget recovery. Exceptional process-fatal retirement failure is not execution-tested. M04 is locally verified; Git checkpoint not confirmed. Historical M04 gate in §14.1 is superseded by this evidence. ETW remains unverified.

## 15. M05–M07 — production data transport mechanisms

Grouped implementation version 0.7.0. Existing M04 control-only behavior remains supported. `transport::ITransport` in `include/kernivex/transport/transport.hpp` provides `listen`, `connect`, `accept`, `send_batch`, `receive`, `shutdown_send`, `close`, endpoint offers and scoped transport counters. `runtime/data_session.hpp` connects these mechanisms to the real producer/consumer processes. No benchmark policy or CLI activation yet. M08 adds workload generation, per-message latency and benchmark output. M09 adds policy-controlled batching/notification choices.

- M05: private data pipe name uses session ID and epoch, first-instance and remote rejection, current-user DACL, child PID verification. One ordered event-overlapped transfer at a time, partial reads/writes continue at the exact offset; no IOCP association. Cancellation must retire before returning, with the same bounded fail-closed process-fatal exception policy as M04. Dedicated event reused only after retirement. No blocking FlushFileBuffers. EOS plus authenticated control feedback is the delivery boundary.
- M06: Winsock 2.2, 127.0.0.1:0, exclusive bind, one accepted connection, listener closed immediately. TCP_NODELAY. Nonblocking send/recv/select synchronous baseline, with deadline and child-exit checks. AUTH is the first data frame, epoch-bound, sequence/QPC zero, 16-byte token from the validated M04 HELLO. The same-user trust boundary still applies; no encryption or protection against hostile code running as the same user. IOCP comes in M10.
- M07: mapping uses the exact architecture offsets, 16 KiB slots, power-of-two slot count 2–1024 (default 64), current-user-only named mapping and auto-reset events. Reserve full view size in each process's own Budget before mapping. Validate layout and identity before accessing slots. Interlocked full barriers publish/retire slots; waiters announce sleep, recheck and clear flag on every path. Full ring applies bounded backpressure; timeout terminates endpoint rather than silently dropping or retrying an uncertain partial batch. Close marks ring closed and wakes peers; consumer can drain published slots. Signed nonnegative 64-bit indices fail closed before overflow. M07 implements sleep-flag notifications only; other strategies planned in M09. Late wakeup counter records timed-out waits observing work, including deadline races. No claim of zero late wakeups until native tests.
- A sender reserves one 2 MiB reusable contiguous batch slot (128 maximum frames), receiver one 16 KiB slot; SHM charges mapping separately. Batch encoded fully before publishing; stream transfer errors are terminal. Frame views are borrowed only until next receive or close. Endpoint objects have single-owner contracts, not concurrent calls on one endpoint. Sender and receiver can operate concurrently on separate endpoints. Destroy endpoint to release its pool reservation; close retires resources but the pool remains owned until destruction.
- Initial endpoint negotiation adds DATA_OFFER and DATA_READY control types after existing IDs; no original ID changed. Initial epoch 1 only. See architecture appendix. Consumer validates DATA order and frame CRC, verifies EOS sequence equals last delivered, then returns count + rolling FNV-1a of (sequence, payload CRC) pairs. Producer compares both before shutdown. This is an integrity/completeness check, not a cryptographic guarantee. Runtime callers must abort on errors. Receiver detects malformed frames, premature disconnection, timeout and sequence errors. Full cross-process error-code propagation and ongoing FEEDBACK instrumentation will be integrated in M08; at this stage producer can receive a generic peer-closure failure when child rejected data.
- Scoped counters count transfer API attempts/published ring slots, successful transfer completions, SHM notification calls and observed wakeups. They include endpoint AUTH setup where applicable. They are not measured NT system-call counts, and are not yet the complete FR-70 instrumentation. No performance claim.

### 15.1 Verification gate

15 new cases (M05:6, M06:4, M07:5); expected 133 total with standard options. Three real 100,000-message cross-process integrity tests, varied payload sizes including zero and max, plus wrong PID/token, first-instance and listener closure, bounded connect/read timeout, fragmentation/corruption/truncation, SHM geometry/collision/budget, full ring and wraparound, 20,000 small-ring concurrent sleep/wakeup transfers, owned child exit. All previous 118 cases retained, version regexes updated to M07. Full workload matrix (FR-23) awaits M08, all notification strategies and million-handoff verification (FR-24) await M09. No claim of M05–M07 native verification yet.

Author runs `ctest --test-dir build-m03 -L transport --output-on-failure` then the full regression suite. Local static checking used Clang C++20 with declaration-only Windows stubs, not the real Windows SDK; pure logic offer/feedback/frame smoke passed with independent Python digest comparison. No native Windows execution in this environment. Existing M01 probe and M02 IOCP-registry limitations remain relevant to M10/M10B. The earlier M04 exceptional fatal-retirement branch is untested and not claimed covered by the new tests.


### 15.2 Author's local verification (17 December 2026)

Submitted `Pasted text(4).txt`: MSVC 19.52.37032.0 x64 Release, SDK 10.0.26100.0, configure successful, 52/52 incremental build steps. One nonfatal C4244 in the test's std::fill int-to-uint8_t conversion, corrected with an explicit uint8_t constant in the M09 patch (native warning-free rebuild still pending). All 15/15 transport tests passed (3.34 s); complete regression suite **133/133** passed (12.72 s), final exit code 0. Three separate 100,000-message tests passed, plus SHM sleep/wakeup/backpressure/timeout, pipe fragmentation/truncation and TCP AUTH. These are integrity test durations, not comparative benchmark measurements. M05–M07 locally verified; Git commit not confirmed. This supersedes the pending native gate in §15.1.

## 16. M08–M09 — measured baseline benchmark and notification policies

Version 0.9.0. Implementation is pending native compilation and execution. Source: `workload/generator`, `telemetry/histogram`, `telemetry/process_stats`, `runtime/measurement`, `runtime/benchmark`, updated data session and transport counters/notifications. The existing 12-byte endpoint offer and legacy final digest remain compatible with all older transport tests. A measured session has a versioned extension, final measurement report and expected count/bytes/checksum validation; see architecture appendix.

- Real producer thread paces a deterministic offered-arrival schedule, fills budgeted frame leases and queues them in a 256-descriptor bounded FIFO, with 512 fixed 16 KiB pool slots (8 MiB). These runtime dimensions are intentionally below the sketch's 4096-descriptor default to fit the per-process 32 MiB budget, including the transport's buffers. Pool and queue exhaustion block with bounded deadlines. On failure stop, close/wake and join the generator before destroying its queue or pool. Transport/control remain single-owner. Application enqueue timestamp is captured when the producer attempts to enqueue, before pool/queue admission, so that admission delay counts in latency; lag versus the scheduled offer is reported independently to expose upstream saturation. The schedule is generated lazily with seeded timing and size streams, not a giant message vector. Short QPC waits yield/recheck, longer waits may Sleep(1); scheduler wakeups may overshoot. No hard real-time claim. Timer calibration and overshoot-based DRAB guard are M12 work.
- Steady Poisson 20k/s, bursty alternating high 100k/s (50 ms) and low 1k/s (200 ms), seeded phase jitter ±10%, mixed size probabilities per design with sizes capped by --size, alternating one-second 2k/s 64-byte and 50k/s requested-size phases, deadline and slow-consumer profiles. All are reproducible for the same seed/build; timing execution is not deterministic. Consumer service delay uses the same bounded QPC pacing and delivery timestamp is taken after that delay. All modes count a miss whenever --deadline-us is nonzero and measured latency exceeds it; 0 disables deadline counting.
- Receiver validates frame CRC/order and measures per-message cross-process QPC enqueue-attempt to delivery latency. The fixed 4096-bin integer logarithmic histogram has at most 1% upward quantile error (or exact small integer-ns bins); max and sample count exact. Feedback contains quantiles, exact miss count, consumer CPU/memory and data counters. Producer independently compares count, bytes and rolling checksum before marking success. No partial failed benchmark is labelled OK; ERROR reporting over the authenticated control channel is best-effort, not guaranteed after abrupt process death.
- Static is b=1/w=0. Fixed uses the configured b and oldest enqueue wait limit; w=0 drains only currently queued frames. Queue-adaptive drains ready frames without intentional delay (default cap 128). All use the 64 KiB encoded batch cap and flush end-of-input. No predictive/deadline-adaptive controller is implemented yet; the DRAB measured-flush/overshoot guard remains M12. Scheduler overshoot is not represented as a hard wait guarantee. Full mode/option validation rejects future modes, IOCP and queue depth >1; legacy probe/help behavior preserved (no-action remains usage exit 2).
- SHM sender now supports per-message, per-batch, sleep-flag and grouped (eight published slots, batch end, or before waiting on full ring). A full-ring boundary always flushes a pending data notification so a batch larger than the ring cannot strand a sleeping consumer. Receiver space events keep the sleep-flag publish/recheck/wait protocol. Batch end bounds intentional signal deferral; no independent periodic notification timer is running. Every actual SetEvent is counted. Notification controls are SHM sender only; explicit --notify with pipe/TCP is usage error. Runtime default sleep-flag. Static/queue-adaptive defaults follow the baseline; explicit SHM overrides enable ablation experiments and are recorded.
- Measured window: producer QPC after data endpoint ready/pool setup through validated final feedback, excluding startup/teardown; consumer QPC delivery timestamps and CPU from first post-ready sample through EOS. Throughput includes paced offer timing, queuing, drain and feedback. CPU is actual GetProcessTimes delta for both processes (including pacing overhead); GetProcessMemoryInfo supplies process private bytes sampled at start/every 1024 deliveries/end and OS working-set lifetime peak; handles sampled similarly. Report per-process statistics and maxima of the two per-process peaks, not a sum of non-simultaneous peaks. Buffer ledger peak is exact for accounted buffers, not total process or kernel memory. `offer_lag_us` percentiles measure generator lateness, not transport latency; do not add percentiles together. `elapsed_ns` is exact integer conversion of measured ticks. FR-70 instrumentation is scoped to actual selected transport data-path wrapper families after setup/AUTH through EOS (send/recv/read/write, waits, resets, completion queries, cancel, peer checks, socket error queries, shutdown, SetEvent); separate submissions (including unsuccessful socket attempts), completions, notifications and observed wakeups. Ring publications are operations, not API calls. Not a complete all-API trace; excludes control/setup/close, pacing/metrics, inlined Interlocked operations. No measured NT syscalls/context switches until ETW M19. Capability results not re-probed in measured interval; Git hash is null until external runner records it. No measured speedup claim.

### 16.1 Verification gate

18 new CTest cases (11 C++ registered + 7 CLI), 151 total with standard options. Label `benchmark` selects all 18. Includes integer histogram quantile accuracy, deterministic workload schedule/bounds, measured wire validation and counter deltas; all six workloads across three separate-process transports, fixed limits, real queue-adaptive backpressure, all four notification modes across processes, 1 million same-process cross-thread handoffs across four policies with batch larger than ring, CLI JSON success and timeout, invalid options. M07 warning correction does not change test behavior. All original 133 tests retained; version regexes updated and no-action diagnostic updated to reflect available benchmark actions. Native verification pending. Local declaration-only Clang C++20 syntax check passed; portable logic harness verified histogram accuracy, six deterministic workload generators, measurement wire/counters and config validation. This is not an MSVC/SDK compile or native transport execution. Existing M01/M02 exceptional async ownership limitations remain tracked for M10/M10B. DRAB/M13+ need interval feedback, live control and migration changes; only final feedback implemented here.


### 16.1 Author's native M09 verification (17 December 2026)

The initial CTest run used M07 binaries against M09 registrations; 19 tests failed. Fresh configuration `build-m09` selected 0.9.0 M09 and exposed the missing platform header before `<psapi.h>` in `src/telemetry/process_stats.cpp`. The one-file header correction was applied. Remaining compilation completed 55/55 steps; `kernivex_bench --version` returned 0.9.0 M09 Release MSVC 19.52.37032.0 x64. The full CTest suite passed **151/151** in 16.81 s (18 benchmark cases, including all six workload profiles, notification tests and the million-handoff test). Author's submitted log: `Pasted text(7).txt`. The final shell expression was mistyped `$LASTEXITCODEm`, so no separate exit code was captured; CTest explicitly reports all tests passing. No independent benchmark performance comparison or manual smoke-run result was supplied. Git commit/push not confirmed. Earlier pending gates are historical.

## 17. M10–M10B — bounded IOCP dispatch and file reader (native gate pending)

- `io/completion_port.hpp/.cpp`: one private completion port per associated file/pipe/socket, single calling owner and fixed table of up to 16 slots. Each successful issue (including immediate success) is retired using GetQueuedCompletionStatus. Pointer/key matching, failed packets, partial issue failure, cancellation and drain are distinct. No user callback or allocation while requests are outstanding; borrowed buffers remain alive through return. On timeout/error request cancellation for remaining slots, record request/completion errors separately and drain for up to 2 additional seconds. Unprovable retirement terminates the run without stack unwinding. No skip-on-success. Multiple operations allowed only for disk reads with disjoint sorted offsets and nonoverlapping buffers.
- `transport` pipe and TCP endpoints associate with IOCP after initial connect/auth; single ordered outstanding transfer, exact partial-transfer loops. Shared-memory remains event/ring-based. `--exec iocp` supported for pipe/socket; synthetic benchmarks have no independent file stage and require `--queue-depth 1`. Invalid combinations rejected. Control channel still uses verified M04 event-overlapped path. Selected data-path API counters now include GQCS calls (counted once under completion_queries) and cancellations, not actual NT syscalls.
- `io/file_reader.hpp/.cpp`: bounded disk reader, up to 16 × 16 KiB reserved application buffer bytes, opens file with read sharing only, snapshot size, exact final partial chunk, disjoint offsets, retired results exposed in original offset order. `read_next(depth)` allows depth changes between groups. `read_next_adaptive` uses completed group duration only: start 1; increase by 1 below 2 ms, halve above 4 ms, otherwise retain, bounded by configured limit. These thresholds are an initial heuristic, not measured optimum. This stage will be integrated into the log demo in M11.
- Runtime resolves I/O Ring exports, queries capabilities and READ support and creates small queues at each reader open. Only READ entries built; one nonwaiting SubmitIoRing per group; match unique tags, validate exact lengths, pop every submitted CQE before reuse. No registration, WRITE or flush. If capabilities/build/submit fail before submission or all CQEs have retired after error, discard/close ring and retry the same unread offset group through IOCP, retaining fallback reason/counters. Timeout drains for a two-second grace then fails the run; ambiguous submission/count/retirement cannot safely fall back and terminates without unwinding. No ring CANCEL implementation in this milestone; never treat CloseIoRing as retirement. Reports ring emulation flag. Completion polling currently Sleep(1) on empty CQ; no claim that ring is faster.
- Existing M02 registry and old M01/standalone probe exceptional cleanup paths are not rewritten. Production IOCP does not use their unlocked raw pointers. Legacy probe/registry exceptional-lifetime limitations remain tracked for final audit; no assertion that all concurrency paths have been proven safe. Single-owner dispatcher does not provide multi-threaded completion workers.

### 17.1 Verification

Expected **164 CTest cases = 151 prior + 13 new** (10 M10, 3 M10B). All prior C++ test registrations retained. Historical `cli_bench_m09_future_exec` now tests invalid depth 2 on an ordered IOCP stream, because the previously planned `--exec iocp` is implemented. M09 measured-offer negative-version test now corrupts version to 99; v1 legacy decode retained and v2 tested explicitly. Version regexes updated.

Sandbox: syntax-only GCC C++20 with temporary Win32 and I/O Ring declarations, including ring-enabled source, no MSVC SDK/link/native execution. Four dispatch scenarios passed in a temporary synthetic API harness (reverse-order completions, timeout/cancel retirement, partial issue failure, failed completion followed by remaining retirement); these are logic checks only, not native capability evidence. No harness/stub included in repository. The current user's Windows SDK/compiler results remain pending.

Native gate: configure and build, run full CTest, then `ctest --test-dir build -R m10b_ring_group_or_fallback -V` and retain actual backend, ring submission/completion and fallback counters. A passing optional test alone does not prove I/O Ring ran; inspect its printed backend. On a supported ring, test expects 20 reads grouped in five submissions of four reads, identical bytes and no fallback. On unsupported/failed ring with safe fallback, test expects correct IOCP result and nonempty reason. Forced ring-failure injection and process-fatal retirement failure are not exercised. No ETW or syscall count evidence.


### 17.2 Author's native M10/M10B verification (17 December 2026)

The first build failed in `src/io/file_reader.cpp` at `IORING_E_WAIT_TIMEOUT` (undeclared identifier in SDK 10.0.26100.0). `kernivex_M10B_sdk_fix.zip` removed the special timeout check for `SubmitIoRing(..., waitOperations=0, ...)`; the nonwaiting submission still requires a successful status and exact submitted count, with fatal handling for ambiguity. After the correction, the last 29/29 build steps completed. Executable version was `0.10.0 (M10B)` Release MSVC 19.52.37032.0 x64. All **164/164 CTest tests passed in 18.41 seconds**, including the real IOCP pipe/socket benchmarks and cancellation retirement. The verbose `m10b_ring_group_or_fallback` test printed `File backend: ioring; ring submissions=5, ring reads=20, ring completions=20, IOCP completions=0, fallback=0`, and passed. This is verified grouping of independent file reads, not a measured syscall reduction or speedup. Source evidence: author's `Pasted text(9).txt`. Git commit/push not confirmed. Older pending gates are historical.

## 18. M11–M12 — log-processing demo and DRAB (native gate pending)

- `runtime/log_records`: bounded splitter retains all input bytes (LF/CRLF included), accepts final non-LF record, counts blank lines, rejects empty files and oversized records (>16344 bytes including newline) or more than 5,000,000 records. Input file is opened read-only through the M10B file reader; the bounded splitter spans independently completed read groups. Generated records are deterministic from seed/sequence, produced on demand (no stored dataset). Format: `INFO status=200 latency_us=42 request=1`; severity first token DEBUG/INFO/WARN/ERROR, exact whitespace-separated status 100–599 and nonnegative latency_us ≤ 1e9. Other/duplicate/malformed fields contribute to unknown/missing categories; no universal web-log parser claim. No raw input lines or path emitted in successful JSON. Binary line boundaries are LF; encoding is not rewritten.
- The producer and separate consumer process calculate counts independently from their own stream views using the same parser, compare a fixed-size summary and sequence/payload digest, and verify delivered file bytes against actual file-read bytes. This is an integrity check, not two independently implemented parsers. Producer worker reuses M03 pool/queue. File-stage buffers share the producer's ledger. File statistics include backend at end, actual submitted reads, completions, fallback count/reason and largest group. Generated inputs have no disk stage. Latency begins when the line is offered to the queue and includes consumer parsing; disk read and line splitting before offer are excluded from IPC latency, included in measured demo wall time. File depth is independent of ordered IPC depth 1.
- `kernivex_demo`: `--input PATH` xor `--generate-lines N` (default 200000 even with no arguments); existing modes static/fixed/queue-adaptive/drab, all transports, existing exec/notify/batch/wait/deadline controls; file-only `--file-backend iocp|ioring` (default prefer ring with existing safe fallback) and `--queue-depth 1..16` (adaptive cap, default 8). `kernivex.demo.v1` JSON contains line count, byte count, severity, top five status codes, logged latency mean/max and IPC latency, digest and summary checks, measured file I/O and controller counters. Runtime failure emits error JSON with no success claim; invalid CLI combinations use stderr.
- `optimization/drab`: starts b=1/w=0; AIMD with 0.9T late and 0.8T comfortable thresholds, pressure from >=50% sender send time or growing queue, observed offered arrivals, fill-time estimate, configured caps, deadline slack cap T/2. EWMA measured send duration (initial 100us, alpha 1/8). Oldest enqueue age limits collection; every batch bounded by 64KiB and 128 records, and never waits intentionally beyond the calculated deadline guard (flush estimate + observed overshoot + 50us). Deadline is soft and overshoot/misses are measured, not guaranteed. Startup measures ten 1ms waitable-timer waits and ten 1ms CV waits and uses the maximum observed overshoot, rounded up. Standard timer fallback if high-res creation fails; no fake calibration on failure. Idle intervals with no sent records clear intentional wait, do not invent P99.
- Measured offer v3 uses same 60-byte size as v2, with flags for log records, variable count (file source only), interval feedback and existing IOCP. v1/v2 decode retained. A new DATA-plane `SAMPLE_MARK` type 0x10 (same epoch, last sent sequence, no payload or timestamp) is sent at a batch boundary when >=50ms elapsed. Consumer accepts only when negotiated, verifies exact boundary and nonempty observed interval, sends 32-byte versioned FEEDBACK (cumulative count, interval count, P99 ns) over the existing authenticated control channel and resets the interval histogram. Parent validates both counts before adapting. This is a synchronous sampling barrier, not a migration drain; it stalls sender while consumer catches up and introduces real overhead. Actual cadence may stretch under backpressure/idle. No separate feedback reader thread yet. Feedback elapsed and controller computation elapsed reported separately; marker data-path operations are counted, control and calibration calls are excluded from selected data-path API counters. No claim that DRAB improves performance until matched experiments. Deadline guard flush count records batches dispatched with estimated guard reached; not a count of all real deadline misses.
- M13+ must preserve measurement continuity across epochs and distinguish SAMPLE_MARK from migration DRAIN_MARK. Periodic report carries only P99/count; later features for CAMO/JACO-X may need extended measurements. Old probe exceptional cleanup paths remain tracked. ETW counts unavailable.

### 18.1 Verification

Expected **178 CTest cases = 164 retained names + 14 new (8 M11, 6 M12)**. Existing CLI tests for formerly planned `drab`/demo input now check a still-planned mode (`camo`), and no-argument demo case checks successful 200000-record default rather than the retired placeholder rejection; version regexes updated. Existing C++ test files unchanged. Native gate pending. GCC C++20 syntax-only of 10 changed/new translation units with temporary Win32 declarations, four portable tests (log parser/wire, every split boundary, controller bounds/AIMD, feedback/flags) passed with native-only functions not executed. CMake test-registration check with temporary dummy targets yielded 178 unique cases, all existing registered names retained. No real Windows I/O performed in sandbox; no native benchmark comparison. See `docs/testing.md` for verification commands.


### 18.2 Actual M12 native checkpoint (18 Dec 2026)

Author log: 0.12.0 M12 Release MSVC 19.52.37032.0 x64, SDK 10.0.26100.0;
70/70 build steps, 178/178 CTest cases (23.19 s), both selected verbose
tests passed (0.21 s). File order: IOCP 15 reads/5 groups; I/O Ring 15
reads/5 groups, 5 ring submissions, no fallback. Timer/CV overshoot
2108 us on the selected calibration test. Bursty DRAB SHM 10,000 messages:
checksum true; no gaps, duplicates, reorders or misses at 5000 us deadline;
34068.764 messages/s, H-binned P99 289.272 us, max 3051 us.
Corrected manual demo command 20,000 generated logs: 927413 bytes,
checksum and independent summary match, elapsed 59.9732 ms,
333482.289 lines/s, IPC P99 908.271 us, 12 soft deadline misses.
All 20,000 batches had one record, timer overshoot 3002 us, guard flushed
all records; do not infer a batching speedup from this run. ETW unavailable.
No Git commit hash or successful commit assumed.

## 19. M13 — migration and threshold baseline (native gate pending)

Implemented synchronous startup-negotiated migration on the existing bounded
sender/control owner and authenticated control pipe. A distinct in-band
MIGRATION_MARK rendezvous stops the receiver at a known boundary before
the control proposal; then candidate connection, readiness, DRAIN_MARK,
DRAINED, COMMIT/ACK, and epoch switch. Producer/consumer digest, histogram,
logical sequence and transport-counter sums survive the change. Pending
records remain in the pre-existing bounded queue; they receive the current
epoch at dispatch, not at enqueue. Normal close uses committed epoch.
Candidate setup failures or explicit precommit faults roll back with ABORT_ACK;
if a stream/control failure prevents a proven rollback the session fails
instead of guessing. Commit ambiguity is exit 6. See migration_protocol.md
for implementation details and deviations from the initial sketch.

Threshold policy uses observed enqueue attempts over closed intervals of
at least 50 ms, 3 consecutive samples above 30k messages/s or below 10k/s,
starts with configured transport and switches between it and SHM. These
are provisional defaults for the baseline, not calibrated measurements.
No switch when starting SHM. Uses fixed batching (default 16/500 us) and
sync/sleep-flag, with the normal byte and queue bounds. Calibration M15,
CAMO M14, JACO-X and ETW remain unimplemented.

191 expected CTest cases (178 retained names plus 11 C++/2 CLI). Tests
cover six ordered pairs with seeded boundaries, explicit precommit faults
and retry, lost commit ACK on both endpoints, bounded slow consumer with
queue backpressure, 100 committed migrations with parent handle sampling,
threshold/negotiation/marker contract and CLI. No Windows test execution in
the managed Linux workspace. Portable C++20 assertions of threshold,
negotiation V4, marker channel, epoch order/shutdown and counter sums passed;
changed translation units syntax-checked using temporary Win32 declarations,
not real SDK headers. Results require the author's native Windows gate.


### 19.1 Actual native M13 first gate (18 Dec 2026)

Author terminal output: 74/74 build steps, 0.13.0 M13, MSVC
19.52.37032.0 x64 Release, SDK 10.0.26100.0. 185/191 tests passed
(26.27 s); all 178 earlier tests passed. Six M13 tests failed at the
same consumer assertion completions == submissions: pipe->socket,
socket->pipe, socket->SHM, SHM->socket, rollback/retry, hundred
migrations. In each case the benchmark returned success and earlier
count/digest/payload/latency-sample/buffer-budget checks passed.
The later migration-count/handle assertions were not reached in the
failed cases. Commit ACK loss, pipe<->SHM, slow consumer and
threshold/wire/CLI checks passed.

Manual 120000-message alternating threshold run starting pipe:
status ok, checksum verified, no gaps/duplicates/reorders/deadline misses,
5 committed migrations, 0 rollbacks, cumulative migration pause 2357.2 us,
final SHM, throughput 22698.287 messages/s, P99 1153.249 us. This proves
live pipe/SHM switching in that run, not a performance improvement or
successful validation of every direction. ETW unavailable.

M13 counter-contract test correction: synchronous TCP increments
submissions before send/recv, and only increments completions on a
successful return. WSAEWOULDBLOCK is a counted unsuccessful attempt
followed by a readiness wait (M08 contract, no pending OVERLAPPED
operation). Therefore exact equality is not required for mixed TCP
epochs. The corrected test checks positive completions <= attempts,
bounds the gap by wait_calls and read_calls+write_calls, retains exact
equality for known pipe/SHM-only paths and prints real counters.
No production source or counter semantics changed. All original
integrity, migration count, rollback, stress and handle tests remain.
Re-run M13 and all 191 tests; M13 remains pending until all pass.


### 19.2 Actual corrected M13 native gate (18 Dec 2026)

Author log Pasted text(20261218-101244).txt: corrective 4/4 build completed.
13/13 M13 cases passed (3.78 s); 191/191 full regression passed
(24.66 s). All six ordered transport pairs passed. Printed pauses in us
(pipe->socket 7099.0, pipe->SHM 1833.7, socket->pipe 1860.4,
socket->SHM 1121.8, SHM->pipe 510.2, SHM->socket 6022.7);
one sample per pair under the test configuration, not calibrated costs.
TCP counter gap validated with measured waits. Rollback/retry, actual
lost commit ACK on both peers, slow consumer budget/backpressure,
threshold/wire and CLI tests passed. Repeated migration test completed
100 committed migrations with sampled parent handles 86 before/89 after
(within predeclared +4 tolerance; not proof of absence of child/kernel leaks).
All 178 earlier tests retained. Source unchanged by test correction.
Git commit/push not confirmed. Manual 120000-message verified benchmark
from §19.1 remains the evidence for actual threshold-driven migration.

## 20. M14 — CAMO

Core gate in optimization/camo.* compares additive microsecond-equivalent
cost estimates. Directed-pair migration cost starts at a clearly labelled
provisional 25000 us-equivalent; candidate savings are
(cost_current-cost_candidate)*conservative_rate*0.5 seconds. Strict > 1.25
times estimated migration cost, best positive net benefit among the three
transport candidates, same candidate and current transport for three
consecutive eligible decisions, session running, no outstanding approval.
First migration may occur after warm-up/hysteresis; subsequent outcomes
impose 2 seconds cooldown (rollbacks double to 4/8/16 seconds maximum).
Successful commit resets cooldown. After a real successful or cleanly
rolled-back attempt, the sender measures wall pause, both processes'
GetProcessTimes delta, and approximates affected records by queued and
pending records at start plus new enqueue attempts during the pause (minimum
1). Pair-specific EWMA alpha 0.25 of pause_us*affected+cpu_us. CPU includes
both processes' work and accounting quantization; affected is an admission
proxy, not a measured count of every delayed message.

M14 costs are provisional microsecond-equivalent priors, not actual calibrated
latencies. Temporary lower-rate proxy is 0.8 times minimum of last three
closed >=50 ms enqueue-attempt rates, not a fitted prediction interval.
Mean delivered payload size and batch size from the just-completed interval
inform provisional cost scores. No future workload schedule read. Reset
history after migrations; preserve global digest/histogram and existing
M13 migration mechanism. Full calibration, forecaster and uncertainty
residuals remain M15; full J objective remains M16/M17. Sync fixed batching
default 16/500 us and sleep-flag, same as threshold baseline.
CAMO JSON reports policy decisions by reason, approvals and outcomes,
last approved conservative benefit and threshold, affected estimate,
measured CPU and last directed-pair EWMA.

198 expected tests (191 retained, 5 C++ and 2 CLI new). Three portable
C++ logic tests (strict margin, candidate hysteresis, pair EWMA, cooldown
doubling and reset, lower-rate proxy and invalid input) passed using
declaration-only Windows headers. Changed/new translation units syntax
checked using GCC and those declarations. No native MSVC build/run in
the managed workspace. Native tests include paced alternating CAMO
benchmark and real log demo, which must preserve integrity and report
internally consistent policy observations and outcomes. The policy can
legitimately choose no migration if observed benefit does not justify cost.


### 20.1 Native Windows evidence (18 December 2026)

Author-supplied terminal output: MSVC 19.52.37032.0, x64 Release,
SDK 10.0.26100.0, 32/32 build steps; M14 7/7 in 6.14 s, full 198/198
in 30.74 s. Version 0.14.0. Manual alternating benchmark, seed 1, starting
pipe, 120000 messages, size 256, batch 16, wait 500 us, deadline 5000 us:
120000 delivered; checksum 5961551088345267175 verified; no gaps,
duplicates, reorders or deadline misses. P99 1141.831 us, maximum 3530.900 us,
elapsed 5286735700 ns, throughput 22698.316 msg/s.
CAMO provisional policy: 104 decisions, 4 warm-up, 97 insufficient benefit,
2 hysteresis, no invalid/cooldown holds, 1 approval/commit, 0 rollback,
891.6 us migration pause, final SHM. Approved benefit 80809.290 vs
required 31250 microsecond-equivalents; rate lower proxy 39609.772 msg/s.
Affected estimate 40; measured CPU delta zero at accounting resolution;
observed cost 35664 and pair EWMA 27666 microsecond-equivalents.
The M13 threshold run on the same nominal setup committed 5 migrations
(2357.2 us total pause, P99 1153.249 us, throughput 22698.287 msg/s).
These are individual runs, not repeat-based evidence of superior performance.
Actual NT syscalls and context switches remain unavailable. Git not confirmed.

## 21. M15 — measured calibration and causal forecast (native gate pending)

Introduces fixed-storage Holt level/trend smoothing (0.3/0.1),
size EWMA 0.2, H=10 closed observations, 64 absolute H-step residuals,
nearest-rank q90, and warm-up of 8 matured residuals. Only forecasts
issued in the past are scored; empirical coverage counts only predictions
that were already ready when issued. Two consecutive errors over three
times the prior quantile trigger level/trend reset and H-interval
uncertainty inflation; a conservative floor at the triggering error
prevents a zero residual quantile from defeating the shift guard.
Forecaster rate is the past enqueue-attempt count per elapsed interval
(backpressure-constrained), mean size from delivered records. The intervals
close at batch boundaries >=50 ms; a migration pause is excluded by the
existing decision timestamp/reset mechanism (H is interval-count, not a
guaranteed real-time horizon).

The Python stdlib runner sweeps all three transports, sync and supported
IOCP, four SHM notification policies, four payload bins (64/256/4096/16344)
and two requested batches (1,16) under a fixed 500 us wait, steady workload.
Actual QPC send_batch wall-time sum excludes control/barriers, and includes
send-side blocking/backpressure. Nonnegative least squares fits intercept
and payload-byte slope using observed, not requested, batch means.
CPU includes both processes, including workload/measurement overhead;
selected wrappers, notifications, observed P99, reference batch, measured
throughput and application buffer peaks are retained. Seed range 1000–1999
is enforced; raw successful runs are preserved separately. No native
coefficients invented or included. The generated table is strict bounded
JSON, validates build/compiler/config/processor count, and requires max-bin
sync data for pipe/socket/SHM sleep-flag. This fingerprint is not a unique
hardware identifier. Calibrate on the evaluation laptop and regenerate
after relevant changes. Calibration uses the smallest measured bin >=
observed size; no extrapolation beyond the largest covered bin.

Explicit --calibration enables CAMO using lower forecast rate and high
rate utilisation feasibility (rho < 0.85) with a heuristic service + fill +
queue + CPU score. No migration when evidence is not ready, targets are
infeasible or the gate is not met. Missing/invalid explicit tables fail
before child startup. Without an explicit path, original provisional CAMO
is retained and clearly labeled (M15 backward-compatibility decision).
Queue factor z=1 and no online P99 correction yet; JACO normalized
objective, per-candidate batching/depth/notification optimization and
fitted queue correction remain future work. This is not proof that a
predicted bound is accurate or a soft deadline is guaranteed.

Expected 205 CTest cases (198 retained, 5 C++ and 2 CLI new).
Four pure M15 tests passed in a portable GCC harness using declaration-only
Windows headers and a minimal Error factory; runtime/app and test source
syntax checks passed with the same declaration headers. Python fit
self-test passed. C++ live wiring uses a synthetic table only to test
integration; real calibration must run natively. Native MSVC build,
205-test pass, measured sweep and calibrated CAMO output remain pending.

### 21.1 M15 laptop evidence

Windows x64 Release 0.15.0 built in 38 steps. All seven M15 tests passed in 4.18 s and all 205 tests passed in 51.81 s. Python fit self-test passed. Seed 1000 produced 32 profiles from 64 native runs. CAMO used the generated calibration with evaluation seed 1 and delivered 120000 alternating-workload messages in order with checksum 5961551088345267175. The 17 warm-up intervals and 88 insufficient-benefit decisions resulted in zero migrations. The run stayed on pipe. Throughput was 22697.815 msg/s, P99 was 7413.164 us, and 2560 messages (2.13%) missed a 5000 us deadline. There were 2885 queue backpressure events. Forecast coverage was 56/78 (71.8%), with 95 scored errors, MAE 28869.937 msg/s and one detected shift. Both integrity and the measured performance limitations belong in the project report.

### 22. M16 implementation and native checks

Independent mode applies DRAB with measured interval P99 and CAMO separately. In shared memory it switches the sender's notification policy at 20000 observed enqueue attempts per second. The file reader retains its existing adaptive independent-read depth. Reactive JACO and predictive JACO enumerate three transports, powers-of-two batch limits and seven wait limits at batch boundaries. Runtime caps, the deadline half-wait limit and 64 KiB framing constrain the enumeration. The reactive load is the preceding measured rate. The predictive load is the H=10 point forecast after warm-up. Missing default calibration leaves joint modes at one message and zero intentional wait. Explicit invalid files fail. All transport changes use the existing CAMO approval and migration protocol.

The objective uses the documented six M16 weights. Calls plus notifications are a selected-wrapper proxy. The deadline term is normalized estimated P99 excess capped at one. The common reference is the matching sync profile with lowest calibration P99. Current M15 summaries pool both calibration batch settings and only include a steady workload. A separately measured best-fixed reference across workloads remains an experiment deliverable. The queue factor remains one. Each transport receives bounded online latency correction from completed interval feedback. Expected batch fill uses the arrival rate and wait cap. A change needs a five-percent predicted gain over three consecutive windows. Ordered IPC depth stays one, with sleep-flag for jointly controlled SHM until M17. JSON exposes candidate counts, fallback windows, configuration changes, feedback cost and correction samples.

Run scripts/verify_m16.ps1 from x64 Developer PowerShell. Expected seven M16 tests, 212 total, then three calibrated real-process runs with identical workload, seed, deadline and caps. Save each JSON and report deadline misses alongside integrity. Native M16 results and any performance benefit remain to be established.

### 22.1 M16 native verification

The supplied Windows output reports 7/7 focused and 212/212 full tests passed. The full suite took 58.85 seconds. All three alternating-workload runs delivered 120000 messages, with checksum 5961551088345267175. Seed 1, 5 ms deadline, starting pipe, batch cap 16 and wait cap 500 us were shared.

| Mode | P99 us | Misses | Migrations | Candidates | Changes |
|---|---:|---:|---:|---:|---:|
| independent | 1449.806 | 0 | 0 | n/a | n/a |
| jaco | 19268.763 | 42923 | 3 | 6678 | 7 |
| predictive | 628.543 | 0 | 1 | 3213 | 7 |

Reactive JACO missed 35.77% of deadlines in this run. The observed timing differences and migration counts warrant repeated runs for assessment of their relationship.

## 23. M17 JACO-X implementation, Windows validation pending

JACO-X uses the H=10 point forecast for nominal cost, upper rate for utilisation feasibility and an additional 0.20-weighted latency sensitivity term, and lower rate for transport benefit. SAFE_DEFAULT uses depth one, batch one and zero intentional wait. The existing normalized objective, bounded consumer feedback correction, candidate hysteresis and migration protocol remain in use.

The search can include four SHM notification policies and independent file-read depths 1/2/4/8 under the requested cap. Ordered IPC depth is always one. The file worker publishes EWMA full-group wall times by depth and consumes the selected depth at the next group boundary. Unmeasured depths use depth-one time times square root of depth until the first complete observation. Read-group delay, amortised read cost per record and high-rate file utilisation participate in the score. These are heuristic estimates. The M15 IPC coefficients come from the native calibration. The cost model still uses M16's interim workload-reference and deadline proxies.

A3 no-depth fixes file groups at one. A4 no-notify fixes SHM notification at per-batch. The no-uncertainty comparison uses the point rate for feasibility and CAMO and removes the width term. M17 currently exposes these three switches. Other experimental ablations remain future work. Logs include actual largest file group and final requested depth. A short run can end before forecast warm-up.

Run scripts/verify_m17.ps1 from Developer PowerShell. Expected 7 focused and 219 total tests, followed by 3 IPC variants and 2 file variants. All five JSON files go to logs/. The alternating comparison starts with SHM to exercise the notification control. Use within-M17 matched settings for comparisons. A larger group or a migration is a policy choice. Retain the observed values.

### 23.1 M17 native evidence

The uploaded Windows transcript shows 7/7 focused tests in 3.61 s and the final 219/219 full run in 48.80 s. The alternating runs started on SHM and each delivered 120000 records with checksum 5961551088345267175. JACO-X measured P99 204.214 us with zero misses; fixed per-batch notification 1013.322 us with zero misses; point-only 221.132 us with 37 misses. Each had zero migrations and ended with per-batch notification. Final strategy alone does not establish which earlier choices produced the observed timings. Both file runs completed 500000 lines, forecast ready, checksum 4179510066700957917. Largest observed group was one in both; the full policy evaluated 24696 candidates and depth-one 6174. Depth greater than one was available in the full search. This workload supplied no observed multi-read group or demonstrated depth speedup. The CSV under results/curated/evidence records these supplied observations.

## 24. M18 benchmark runner and analyzer

See benchmarks/profiles/README.md for the executable experiment plan, resume behavior, warm-up semantics, selection metric and remaining evaluation limitations. The analyzer rejects integrity failures and excludes matched cells with divergent checksums. The M18 verification script produces native raw JSON and curated Markdown/CSV/JSON. Expected 3 focused CTest entries and 222 in the complete suite. The Python test entry exercises the plan, statistics, and filesystem pipeline with synthetic test data. These tests do not supply native timing results. Smoke is the toolchain check. Standard-profile results remain the M18 evaluation gate.

M18 gate passed: smoke 24/24, standard 720/720; native curated evidence M18-standard-20261218-231957-540. Power mode unrecorded. M19 is a separate probe built by scripts/verify_m19.ps1.

M19 native standalone probe compiled and returned status blocked, stage StartTrace, Win32 code 5, with all counts null. Evidence results/curated/evidence/M19-etw-report.json. The non-elevated account could not start kernel tracing. Actual NT syscall and context-switch counts remain unavailable; do not equate Win32 wrapper counts to NT syscalls.

## 25. Proposal gap-closing, Stage A (UNVERIFIED until the Windows run)

Stage A closes two proposal gaps in the I/O path. Neither is claimed verified: a sandbox MinGW cross-compile is not MSVC evidence.

- Scatter/gather for sockets (proposal section 6.3): `protocol::encode_header` writes only the 40-byte header; `Endpoint::send_batch` now sends `{header, payload}` segments of the whole batch in one `WSASend` over several `WSABUF`s (`Wire::write_gather`, `Tcp::write_gather`, and an `io::Request::gather` field for the IOCP path), instead of copying every payload into one contiguous buffer. Partial sends advance a segment cursor. Pipes and shared memory keep the copy path. The frame bytes on the wire are identical, so the consumer is unchanged.
- Batched completion retrieval (proposal section 6.5 and FR-13): multi-read file groups retire through `GetQueuedCompletionStatusEx`, which can dequeue several completion packets in one call. The single ordered pipe/socket request keeps `GetQueuedCompletionStatus`. `completion_queries` is therefore at most `completions` for file groups.

Because the socket send path changed, the M16-M18 socket measurements describe the old copy path. Re-run the evaluation after all stages are verified; do not mix old and new socket numbers.

New tests: `m03_frame_header_only_matches_encode`, `m06_socket_gather_large_batches`, `m10_file_batched_completion_retrieval`. Run `scripts/verify_stage_a.ps1`; the expected CTest count is 225 (222 + 3).

## 26. Proposal gap-closing, Stage B (UNVERIFIED until the Windows run)

- Controlled CPU and memory contention (proposal section 16): `--contention none|cpu|memory` on `kernivex_bench` and `kernivex_demo`. The load runs in a separate helper program, `kernivex_load.exe`, started inside a Job object with KILL_ON_JOB_CLOSE (it cannot outlive the benchmark) and with its own time limit. The helper is separate so that it does not distort the producer's CPU readings or the CPU deltas CAMO measures around a migration. CPU: half of the logical processors, normal priority, integer busy loops. Memory: at most 4 threads, 32 MiB each (at most 128 MiB), pseudo-random cache-line stride. There is a fixed 300 ms settle time before the measured run. No elevation, no priority boost. The JSON has a `contention` object (kind, helper_threads, mib_per_thread).
- Ablations (docs/testing.md section 6.2): `--ablation no-prediction` (A1: JACO-X decides from the last observed rate and size instead of the Holt forecast, keeping the uncertainty interval around it), `no-migration` (A5: only settings on the current transport are candidates), `no-hysteresis` (A6: no 5 percent improvement margin and no 3-window streak for local setting changes; CAMO's own migration admission and cooldown are NOT removed, because they protect against migration thrashing). A2, A3 and A4 already existed.
- Decision overhead (section 17): the runtime already reported `controller.overhead_us_total` and `decisions`. The analyzer now derives `controller_us_per_decision`.
- Experiment profiles `ablation` (420 runs: fixed-calibrated, jaco-x and five ablations, 6 workloads, 2 sizes, 5 seeds) and `contention` (270 runs: static x3, fixed-calibrated, camo, jaco-x, each under none/cpu/memory, 3 workloads). The `standard` profile is unchanged, so M18 results stay comparable. Run them with `scripts/verify_m18.ps1 -ProfileName ablation` or `contention`.

Not claimed: no hypothesis result. Whether the ablations help or hurt is decided only by the measured runs.

New tests: 8 in `stageb_*` plus 6 CLI tests (label `stageb`). Run `scripts/verify_stage_b.ps1`; the expected CTest count is 239 (225 + 14).

## 27. Proposal gap-closing, Stage C1 (UNVERIFIED until the Windows run)

- RQ5 (proposal section 15): `scripts/run_demo_comparison.py` runs the real log-processing demo (`kernivex_demo`) on the same generated log under static pipe/socket/shm, the calibrated fixed configuration, DRAB, CAMO, independent optimization and JACO-X. It first checks that every variant produced the identical application result (line, severity and status-code counts, checksum), then reports median end-to-end time and IPC P99 with paired bootstrap intervals against the conventional mechanisms and the fixed reference. Verdicts are "better", "worse" or "inconclusive" from measured runs only.
- Performance-regression tests (section 19), count based so that they do not depend on machine speed: batching must at least halve the producer's data-moving calls and not increase total API calls (pipe and socket); repeated runs must not leak handles (at most 4 more than after a warm-up run); the demo result must be identical across mechanisms.
- Tests: 3 new (`stagec1_*`, label `stagec1`) and 4 new Python tests inside `m18_experiment_tools`. Expected CTest count 242. Run `scripts/verify_stage_c1.ps1` (add `-Full` for the 5-seed, 200000-line RQ5 measurement).

Not claimed: no RQ5 outcome is stated until the measured run exists.

## 28. Proposal gap-closing, Stage C2 (UNVERIFIED until the Windows run)

- FR-20 experiment controls: the dashboard has a run panel (see dashboard/README.md). The browser can only choose whitelisted options; `dashboard/runner.py` validates them, builds the argument list without a shell, runs one native program at a time with a 300 s limit, supports cancel, and reports failures honestly. Localhost only, Host-name check and a required custom header protect against other web pages.
- Section 20 (pandas and Matplotlib): `scripts/plot_results.py` draws median/IQR policy bars, paired-difference forest plots, a contention figure and a JACO-X ablation figure from a curated `summary.json` into `<folder>/plots`. Only measured values are drawn.
- `requirements.txt` now lists Flask, pandas and Matplotlib.
- Tests: `stagec2_dashboard_tests` (10 tests, including 8 for the run controls) and `stagec2_plot_tests` (3 tests). Expected CTest count 244. Run `scripts/verify_stage_c2.ps1` with the project venv active.

