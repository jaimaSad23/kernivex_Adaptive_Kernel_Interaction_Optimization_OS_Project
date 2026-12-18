# KERNIVEX — Requirements

Version 0.5 (M02 locally verified) · 16 December 2026
**Every requirement below has status UNVERIFIED.** Status changes only when `docs/development_status.md` records local evidence. The platform *capabilities* these requirements rely on were verified by the standalone probe (`docs/environment_report.md`); that is not the same as the requirements being implemented.

How to read the tables:

- **Priority:** *Core* (must have), *Cap* (capability-dependent: attempt, report blockers), *Opt* (optional, only after core validation).
- **Verify by:** the test or benchmark planned to prove it (IDs defined in `docs/testing.md`).
- "shall" = mandatory behaviour.

---

## 1. Functional requirements (FR)

### 1.1 Process lifecycle and session

| ID | Requirement | Priority | Verify by |
|---|---|---|---|
| FR-01 | The producer shall start the consumer with `CreateProcessW`, passing only a session identifier on the command line. | Core | T-INT-01 |
| FR-02 | Both processes shall complete a versioned handshake (HELLO / HELLO_ACK) over a session-specific control channel within a bounded timeout (default 5 s). | Core | T-INT-01, T-INT-02 |
| FR-03 | The producer shall verify the connected peer's process ID (`GetNamedPipeClientProcessId`) equals the child it spawned; a mismatch aborts the session. | Core | T-INT-03 |
| FR-04 | Shutdown shall be cooperative (SHUTDOWN / SHUTDOWN_ACK) and bounded; if the peer does not exit in time, the producer shall terminate the child it created and report an error. | Core | T-INT-04 |
| FR-05 | Unexpected peer exit or closure shall be detected and reported with exit code 1, without hanging. | Core | T-INT-05 |

### 1.2 Message protocol

| ID | Requirement | Priority | Verify by |
|---|---|---|---|
| FR-10 | Every message shall travel as a frame with the 40-byte header defined in architecture.md §4 (magic, version, type, flags, epoch, sequence, enqueue timestamp, payload length, payload CRC-32). | Core | T-UNIT-01 |
| FR-11 | A frame shall not exceed 16 384 bytes; larger payloads shall be rejected at the API with an error, never truncated. | Core | T-UNIT-02 |
| FR-12 | Receivers shall reject frames with a bad magic, unsupported version, invalid length or CRC mismatch, and report an integrity failure (exit 3). | Core | T-UNIT-03, T-INT-06 |
| FR-13 | Partial reads and writes shall be handled; a frame may arrive in any number of pieces. | Core | T-UNIT-04, T-INT-07 |
| FR-14 | Data sequence numbers shall start at 1 and increase by exactly 1 per application message across all epochs. | Core | T-INT-08, T-MIG-01 |

### 1.3 Transports

| ID | Requirement | Priority | Verify by |
|---|---|---|---|
| FR-20 | A named-pipe transport shall use `CreateNamedPipeW` with `PIPE_REJECT_REMOTE_CLIENTS` and `FILE_FLAG_FIRST_PIPE_INSTANCE`, local only. | Core | T-INT-10 |
| FR-21 | A loopback TCP transport shall use Winsock2 bound to 127.0.0.1 on an ephemeral port, accept exactly one connection, authenticate it with a per-session token received over the validated control channel, then close the listener. | Core | T-INT-11 |
| FR-22 | A shared-memory transport shall use `CreateFileMappingW`/`MapViewOfFile` with a bounded single-producer/single-consumer ring holding offsets only (no process-local pointers), plus named events for wake-up. | Core | T-INT-12, T-UNIT-10 |
| FR-23 | All three transports shall pass the same integrity test suite (no gaps, duplicates, reorders or CRC errors) for every workload. | Core | T-INT-13 |
| FR-24 | The shared-memory transport shall support notification strategies `per-message`, `per-batch`, `sleep-flag` and `grouped`, with no missed wake-ups. | Core | T-UNIT-11, T-INT-14 |

### 1.4 Batching and queues

| ID | Requirement | Priority | Verify by |
|---|---|---|---|
| FR-30 | The sender shall support fixed batching (batch size b, maximum wait w). | Core | T-UNIT-20 |
| FR-31 | The sender shall support queue-only adaptive batching (flush whatever is queued, no intentional wait). | Core | T-UNIT-21 |
| FR-32 | The sender shall support DRAB adaptive batching as specified in algorithms.md §2. | Core | T-UNIT-22 |
| FR-33 | A batch shall be flushed when any trigger fires: count ≥ b, bytes ≥ batch byte cap, oldest age ≥ w, deadline guard, drain or shutdown. | Core | T-UNIT-20 |
| FR-34 | All queues shall be bounded. When full, the producer API shall block with a timeout or return a "would block" result (backpressure); messages shall never be dropped silently. | Core | T-UNIT-23, T-INT-15 |
| FR-35 | Buffers shall come from a reusable pool limited by the application buffer budget (default 32 MiB). | Core | T-UNIT-24 |
| FR-36 | At start-up the runtime shall measure the waitable-timer overshoot (requested vs actual wait), and DRAB, the deadline guard and the JACO-X latency model shall use the measured value instead of assuming timers fire on time. (Measured on the author's laptop: 1000 µs requested → 1566–2013 µs actual.) | Core | T-UNIT-25, T-PERF-04 |

### 1.5 Asynchronous I/O

| ID | Requirement | Priority | Verify by |
|---|---|---|---|
| FR-40 | An `iocp` execution mode shall perform pipe, socket and file I/O with OVERLAPPED operations completed through an I/O completion port. | Core | T-INT-20 |
| FR-41 | A buffer or OVERLAPPED structure shall not be reused until its completion has been retired. | Core | T-UNIT-30, T-INT-21 |
| FR-42 | Outstanding operations shall be cancellable with `CancelIoEx`, and cleanup shall wait (bounded) for each cancelled operation's completion. | Core | T-INT-22 |
| FR-43 | Each ordered byte stream shall have at most one outstanding send at a time. Depth d > 1 shall be used only for independent operations (file reads at distinct offsets) or a documented safe receive model. | Core | T-UNIT-31 |
| FR-44 | The eligible outstanding depth d for independent operations shall be adaptable at run time within 1–16. | Core | T-UNIT-32 |
| FR-45 | When a run-time probe confirms I/O ring support and `IORING_OP_READ`, the file-read stage shall be able to submit several reads with one `SubmitIoRing` call, with an adaptive number of reads per submission (milestone M10B). | Core (advanced) | T-CAP-02, T-RING-01..03 |
| FR-46 | If I/O rings, the READ operation or ring creation are unavailable or fail, the file-read stage shall fall back to OVERLAPPED/IOCP reads automatically, with identical output. Untested ring operations (write, flush and others) shall not be used. | Core | T-RING-04 |

### 1.6 Migration

| ID | Requirement | Priority | Verify by |
|---|---|---|---|
| FR-50 | The runtime shall switch between any two transports during a run using the protocol in migration_protocol.md (independent control channel, epoch, agreed drain boundary). | Core | T-MIG-01..06 |
| FR-51 | A migration that fails before commit shall roll back to the old transport with no loss, duplication or reordering. | Core | T-MIG-07 |
| FR-52 | If the commit outcome is ambiguous, both sides shall fail closed (stop, report exit 6), never guess. | Core | T-MIG-08 |
| FR-53 | Memory used during migration shall stay within the buffer budget (pending messages are held in a bounded queue). | Core | T-MIG-09 |
| FR-54 | A threshold-migration baseline policy shall exist. | Core | T-UNIT-40 |
| FR-55 | The CAMO policy shall decide migrations using measured migration cost, conservative benefit, hysteresis and cooldown (algorithms.md §3). | Core | T-UNIT-41 |

### 1.7 Prediction and optimization

| ID | Requirement | Priority | Verify by |
|---|---|---|---|
| FR-60 | A causal forecaster shall predict arrival rate (and size statistics) over horizon H using only observations up to the current control interval. | Core | T-UNIT-50, T-UNIT-51 |
| FR-61 | An uncertainty estimator shall produce a prediction interval from past forecast errors. | Core | T-UNIT-52 |
| FR-62 | JACO-X shall evaluate a bounded set of transport-specific feasible configurations with J(x) and select the minimum, subject to hysteresis, CAMO gating for transport changes and a safe fallback. | Core | T-UNIT-53..56 |
| FR-63 | Reactive JACO, predictive JACO and independent-policy variants shall be selectable with `--mode`. | Core | T-CLI-03 |
| FR-64 | A calibration procedure shall measure per-transport costs and store them in a JSON calibration file. | Core | T-PERF-01 |

### 1.8 Instrumentation and tools

| ID | Requirement | Priority | Verify by |
|---|---|---|---|
| FR-70 | The runtime shall count separately: logical messages, Win32 calls made by KERNIVEX wrappers, submissions, completions, notification calls (SetEvent/ReleaseSemaphore), and wake-ups. | Core | T-UNIT-60 |
| FR-71 | End-to-end latency shall be measured per message with QueryPerformanceCounter and summarised in a bounded histogram (P50/P95/P99/max). | Core | T-UNIT-61 |
| FR-72 | CPU time (both processes), application buffer peak, private bytes, working set and handle count shall be reported separately. | Core | T-INT-30 |
| FR-73 | NT syscall and context-switch counts shall be reported only from attributed, reliable ETW data with lost-event counts; otherwise `"unavailable"`. | Cap | T-CAP-01 |
| FR-74 | `kernivex_bench.exe` shall implement the CLI contract in project_spec.md §6.1, including `--help`, `--json` and explicit rejection of unsupported options. | Core | T-CLI-01..05 |
| FR-75 | `kernivex_demo.exe` shall process real or generated log lines and report a completeness checksum. | Core | T-INT-40 |
| FR-76 | `scripts/run_benchmarks.py` shall run profiles smoke/standard/full with `--repeats N`, one benchmark at a time. | Core | T-TOOL-01 |
| FR-77 | `scripts/analyze_results.py` shall summarise raw results into curated CSV/JSON/Markdown. | Core | T-TOOL-02 |
| FR-78 | `dashboard/app.py` shall serve results on 127.0.0.1 only. | Core | T-TOOL-03 |

### 1.9 Optional

| ID | Requirement | Priority | Verify by |
|---|---|---|---|
| FR-90 | Dependency-aware file I/O ordering. | Opt | later |
| FR-91 | Fairness across multiple flows. | Opt | later |
| FR-92 | Multiple producers/consumers. | Opt | later |

---

## 2. Non-functional requirements (NFR)

| ID | Requirement | Priority | Verify by |
|---|---|---|---|
| NFR-01 | **Platform:** native Windows x64, C++20, MSVC, Windows SDK, CMake + Ninja (single-config Release), CTest. No WSL, Docker, database, GPU or cloud. | Core | M01 build log |
| NFR-02 | **Build resources:** builds shall succeed with `--parallel 2` (or 1) on an 8 GB laptop. | Core | M01 build log |
| NFR-03 | **Privileges:** normal runtime shall not require administrator rights. | Core | T-INT-50 (run as standard user) |
| NFR-04 | **Memory:** application-owned buffers shall stay within the configured budget (default 32 MiB per process); peak usage is reported. | Core | T-INT-15, T-PERF-02 |
| NFR-05 | **Boundedness:** every wait has a timeout; every queue has a capacity; every run ends within `--timeout-s`. | Core | T-INT-16 |
| NFR-06 | **Correctness:** in every successful supported run, FIFO order, integrity and completeness are preserved; any violation makes the run fail (exit 3). | Core | all integration tests |
| NFR-07 | **Resource safety:** HANDLE, SOCKET, mappings and pending I/O are owned by RAII objects; no leaks after a run (handle count returns to baseline). | Core | T-INT-31, T-MIG-10 |
| NFR-08 | **Security:** session-specific object names; access restricted to the current user; peer PID validation; socket token authentication; all lengths and counts validated; no disabling of security features. | Core | T-INT-03, T-INT-11, T-UNIT-03 |
| NFR-09 | **API discipline:** documented APIs only; no undocumented syscall numbers; `WaitOnAddress` is not used for cross-process synchronisation. | Core | code review checklist (testing.md §8) |
| NFR-10 | **Timing honesty:** no hard real-time claims; deadlines are soft and misses are counted. | Core | doc review |
| NFR-11 | **Measurement honesty:** Win32 calls, NT syscalls, logical messages, submissions, completions, notifications and context switches are never conflated; unavailable metrics are labelled, not estimated. | Core | T-UNIT-60, doc review |
| NFR-12 | **No future information:** policies use only past observations and offline calibration done on separate seeds. | Core | T-UNIT-51 (causality test), code review |
| NFR-13 | **Reproducibility:** given the same binary, seed, workload and profile, the generated message stream is identical; results record build and machine information. | Core | T-UNIT-70 |
| NFR-14 | **Controller overhead:** controller CPU time is measured and reported for every adaptive run. | Core | T-PERF-03 |
| NFR-15 | **Output discipline:** with `--json`, stdout holds exactly one JSON document; logs go to stderr; errors give a nonzero exit code. | Core | T-CLI-02 |
| NFR-16 | **Usability for a beginner:** every milestone provides exact PowerShell commands, expected behaviour and an acceptance gate. | Core | milestone review |
| NFR-17 | **Repository hygiene:** build outputs, virtual environments, raw traces, large datasets, secrets and local logs are git-ignored; small curated evidence is committed. | Core | `.gitignore` review |
| NFR-18 | **Privacy:** the tools never read personal data; generated logs are synthetic. | Core | doc review |

---

## 3. Constraints and assumptions

| ID | Item |
|---|---|
| CA-01 | One producer and one consumer process on the same machine, same user session. |
| CA-02 | Maximum frame 16 KiB; generated data files 10–100 MiB. |
| CA-03 | QueryPerformanceCounter values are comparable between the two processes on one machine — to be validated in M02 before latency results are trusted (risk R-10). |
| CA-04 | The author's laptop: Windows 11 Pro build 26300.10075, x64, 8 logical processors, 7.8 GiB RAM, MSVC 19.52.37032, Windows SDK 10.0.26100.0 (docs/environment_report.md). |
| CA-06 | Builds define `NTDDI_VERSION=0x0A00000C`; `0x0A00000B` failed to compile `ioringapi.h` with this SDK (author's local evidence). |
| CA-05 | The author compiles and runs everything; the assistant cannot execute native Windows programs. |

## 4. Traceability

Each test in `docs/testing.md` lists the requirement IDs it covers. `docs/development_status.md` tracks each requirement's status with links to evidence.

## 5. Verification records (updated 16 Dec 2026, M01)

Only requirements touched by M01 are listed. Every requirement not listed here remains **UNVERIFIED / NOT STARTED**.

| ID | Status | Scope of the evidence | Evidence |
|---|---|---|---|
| NFR-01 | **PASS** | Native x64 C++20 build with MSVC 19.52, Windows SDK 10.0.26100.0, CMake 4.5.1, Ninja (single-config Release), CTest | configure/build exit code 0 (author); `M01_ctest.txt` |
| NFR-02 | **PASS** | Build completed with `--parallel 2` on the 8 GB laptop | author's build report |
| NFR-03 | **PASS (M01 scope)** | All capability probes and all 40 tests ran without administrator rights (`elevated=false`) | `M01_capabilities.json`; `environment_check.txt` |
| NFR-15 | **PASS (capability report only)** | `--probe-capabilities --json` printed exactly one parseable JSON document on stdout, with progress on stderr; error messages go to stderr with empty stdout | `M01_capabilities.json`; CTest `cli_bench_probe_json`, `cli_*_unknown_option`, `cli_*_no_action` |
| FR-74 | **PARTIAL** | `--help`, `--version`, explicit rejection (exit 2) of unknown, value-on-flag and not-yet-implemented options are verified. The benchmark options themselves are not implemented (M08+). | CTest `cli_bench_*` |
| FR-45 / FR-46 | **NOT STARTED** (capability verified) | The platform supports I/O ring READ and a 4-entry single submission; the M10B backend and its fallback do not exist yet | `docs/environment_report.md` §4 |
| FR-36 | **NOT STARTED** (need confirmed) | Timer overshoot measured in four runs (1 ms → 1.03–2.01 ms); calibration code not written | `docs/environment_report.md` §3B |
| FR-73 | **UNVERIFIED** | ETW not attempted (non-elevated, not in Performance Log Users); deferred to M19 | `capability_probe.txt` `etw_permissions` |
| NFR-09 | **PASS for M01 code (review)** | M01 code uses documented APIs only; the I/O ring functions are resolved with `GetProcAddress`; no undocumented syscalls; no `WaitOnAddress` | code review of the M01 sources |

### 5.1 M02 additions (17 Dec 2026) — **PASS locally (M02 scope), 17 Dec 2026: CTest 77/77, evidence `M02_ctest.txt`**

| ID | M02 contribution | Status | Planned evidence |
|---|---|---|---|
| NFR-07 (resource safety) | RAII owners for HANDLE, SOCKET and mapped views with documented ownership rules; tests prove real cleanup (named object destroyed, address range freed, socket rejected, handle count back to baseline) | PASS (M02 scope) | `os_handle_*`, `os_mapped_view_unmaps_memory`, `os_socket_close_and_winsock_session` |
| NFR-05 (boundedness) | all M02 waits bounded (5 s); registry capacity bounded; shutdown deadline with quarantine | PASS (M02 scope) | `os_qpc_cross_process_ping_pong`, `unit_registry_shutdown_quarantines_in_flight` |
| NFR-11 (measurement honesty) | QPC conversions never wrap or truncate silently; QPC resolution kept distinct from timer wake-up precision | PASS (M02 scope) | `unit_clock_*`, `os_clock_frequency_and_monotonic` |
| CA-03 (cross-process QPC comparability) | bounded parent/child ping-pong checks t0 ≤ t1 ≤ t2 (±1 tick, as documented by Microsoft) | PASS (M02 scope) | `os_qpc_cross_process_ping_pong` |
| FR-41, FR-42 (no early reuse; cancellation) | foundation only: `OverlappedOperation` lifecycle, separate cancel-request and final status, `OperationRegistry` never frees in-flight operations | FOUNDATION PASS (engine M10) | `unit_op_*`, `unit_registry_*`, `os_op_real_*` |
| FR-74 (CLI contract) | parser now supports value options, bounds, duplicates, conflicts, planned options; programs still reject later-milestone options | PARTIAL (M02 scope PASS) | `unit_cli_*`, `cli_*_duplicate_option` plus the M01 CLI tests |
| NFR-15 (output discipline) | logging writes to stderr only; JSON writer validates document completeness | PASS (M02 scope) | `unit_log_*`, `unit_json_*`, `cli_bench_probe_json` |
| NFR-09 (API discipline) | M02 code uses documented APIs only; reference in `docs/windows_api_reference.md` | IMPLEMENTED (review) | code review |

New requirement recorded in M02:

| ID | Requirement | Priority | Verify by |
|---|---|---|---|
| NFR-19 | Errors shall keep their domain (Win32, Winsock, HRESULT, KERNIVEX) and original code; the last-error value shall be captured immediately after the failing call. | Core | `unit_error_*`, `os_error_last_error_captured_immediately` |


### M03/M04 incremental verification (17 December 2026)

M03 local CTest evidence: 98/98, all 21 new cases repeated three times. FR-10/11/12 and FR-13 framing/parser portions, FR-34/35 queue/buffer accounting have local M03 component-test evidence; end-to-end transport/workload portions remain pending. M04 process/control tests for FR-01–05 **PASS in M04 scope**: 20/20 repeated three times, 118/118 full local suite (11.06 s). NFR-04/05/08 remain partial until integrated runtime verification. No later requirements are marked complete by this patch.


### M05–M07 grouped implementation (native verification pending)

FR-20/21/22 implemented and pending corresponding native transport tests. FR-13/14/23 integration verification pending; all workload variants await M08. FR-24 is partial implementation (sleep-flag only); M09 adds remaining notification policies and larger stress coverage. FR-34/35 component evidence retained; integrated transport accounting/backpressure pending. FR-70 scoped transport counters only; full instrumentation awaits M08. FR-40–46 and later optimization/migration requirements remain unverified. No benchmark improvement or measured syscall reduction claimed.


### M07 native verification and M08–M09 implementation (17 December 2026)

133/133 tests passed locally, including all 15 transport tests and three 100,000-message integrity cases. FR-20/21/22 have corresponding verified native transport evidence, FR-13/14/23 have transport-scope evidence; full paced workload matrix is now implemented but awaits M09 testing. FR-24, FR-30/31, FR-71/72 and the current CLI/JSON portion of FR-74 implemented, awaiting native verification. FR-33 count/bytes/oldest age/drain implemented; DRAB deadline guard and FR-36 overshoot calibration remain M12. FR-70 scope extended to selected actual data-path API families, not all runtime APIs. FR-73 NT syscall/context switch metrics unavailable until M19. M10–M21 not marked complete. See development_status §16 for measurement scope and limitations.


### M10–M10B verification update (17 December 2026)

M09 author CTest: 151/151 passed. M10/M10B FR-40–46 implementation awaiting native verification; pipe/TCP IOCP and independent disk-read groups, cancellation/drain, depth 1–16 between file groups, READ-only I/O Ring grouped submission with safe fallback. File stage is directly tested but M11 application integration pending. The ring test accepts a clearly reported fallback, so inspect actual backend before marking ring execution PASS. Unsafe/ambiguous retirement fails closed; no claim that arbitrary I/O driver hangs are recoverable. ETW/kernel counts remain unavailable. See development status §17.


M10/M10B native checkpoint (author log `Pasted text(9).txt`): 164/164 tests passed (18.41 s); actual ring backend produced 20 reads, 5 submissions, 20 completions, no IOCP completion or fallback. FR-70 selected I/O counters remain scoped; no measured NT syscall claim. M11 FR-75 log processing and M12 FR-32/33/36 adaptive batching and calibrated guard are now implemented and await native verification (178 expected cases). Interval feedback uses a synchronous boundary barrier and thus has measurable overhead; real comparative evaluation and M13+ remain pending.


M12 native gate passed on author's Windows laptop: 178/178 (23.19 s).
FR-75 demo and DRAB FR-32/33/36 verified in the reported cases. M13
FR-50–54 implemented and native verification pending. FR-51 rollback
requires old data and control integrity; otherwise abort rather than resume
uncertain state. FR-52 ambiguous commit exit 6 tested by planned native
fault test. Threshold constants provisional until M15 calibration.


M13 native gate passed: 191/191 full, 13/13 M13. FR-50–54 verified in tested
conditions; handle test tolerated +3 parent handles within +4 tolerance.
M14 FR-55 implemented (strict benefit margin, hysteresis, per-pair measured
migration cost EWMA, cooldown and rollback backoff) with provisional
cost/rate estimates. Native M14 verification pending; fitted uncertainty
and calibrated objective are later milestones.
