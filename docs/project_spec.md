# KERNIVEX — Project Specification

| Field | Value |
|---|---|
| Document | `docs/project_spec.md` |
| Version | 0.2 (M01: environment verified, I/O Ring milestone M10B added) |
| Date | 16 December 2026 |
| Course | CSE323 Operating Systems |
| Source of truth | `MASTER_SPEC.txt` v1.0 (author's master specification) |
| Implementation status | Standalone capability probe **verified locally** (docs/environment_report.md). Main skeleton (M01) delivered, **pending local build and CTest**. Everything else planned and UNVERIFIED. |

This document is the hub. Details live in the linked documents; if two documents disagree, this one and `docs/requirements.md` win until the conflict is fixed.

---

## 1. Purpose

KERNIVEX is a reusable C++20 user-space library and toolset for **two cooperating native Windows processes**. It moves framed messages between them over one of three local transports, batches those messages adaptively, can switch transport while running without losing or reordering messages, and chooses its configuration with a predictive, uncertainty-aware joint optimizer. A real log-processing application demonstrates usefulness; a benchmark tool, analyzer and local dashboard support the research evaluation.

**Research question (hypothesis, not a claim):** Under fluctuating workloads, does selecting the configuration *jointly* — transport, batch size, maximum intentional wait, eligible outstanding I/O depth and notification strategy — with short-term prediction and uncertainty, give a better latency/cost trade-off than selecting each part *independently*?

## 2. Scope

### 2.1 Core scope (must be delivered)

| ID | Core item | Detail document |
|---|---|---|
| S-01 | Native process lifecycle (parent spawns child, handshake, bounded shutdown) | architecture.md §5.1 |
| S-02 | Common framed message protocol with integrity check | architecture.md §4 |
| S-03 | Three transports: named pipe, loopback TCP, shared-memory SPSC ring | architecture.md §3 |
| S-04 | Fixed batching and queue-only adaptive batching baselines | algorithms.md §6 |
| S-05 | DRAB adaptive batch size and wait | algorithms.md §2 |
| S-06 | Safe live IPC migration (control channel, epoch, drain boundary) | migration_protocol.md |
| S-07 | CAMO migration-cost policy | algorithms.md §3 |
| S-08 | Bounded queues, backpressure and a reusable buffer pool | architecture.md §6 |
| S-09 | Grouped shared-memory notifications | architecture.md §3.3 |
| S-10 | OVERLAPPED and IOCP execution mode, with cancellation | architecture.md §5.3 |
| S-11 | Adaptive eligible outstanding queue depth (independent operations only) | algorithms.md §5.4 |
| S-12 | Causal workload forecasting and uncertainty estimation | algorithms.md §4 |
| S-13 | JACO-X joint configuration scoring with safe fallback | algorithms.md §5 |
| S-14 | Real instrumentation (separate counters, latency histograms, CPU, memory) | architecture.md §7 |
| S-15 | Deterministic workload generation and replay | testing.md §4 |
| S-16 | Unit, integration and migration tests (CTest) | testing.md |
| S-17 | Benchmark runner, analyzer, baselines and ablations | testing.md §5–6 |
| S-18 | Log-processing demonstration application | architecture.md §8 |
| S-19 | Flask dashboard on localhost | architecture.md §9 |
| S-20 | Documentation, beginner guide and viva preparation | all docs |
| S-21 | **Adaptive I/O Ring read submission batching (M10B)** — several file reads per `SubmitIoRing` call for the file-read stage, adaptive batch/depth, with a run-time probe and automatic fallback to OVERLAPPED/IOCP. Only operations verified by the probe (READ, plus registration and CANCEL) are used; writes are out of scope until probed. Added by the author on 16 Dec 2026 after local evidence (environment_report.md §4). | algorithms.md §5.4; architecture.md §5.3 |

### 2.2 Capability-dependent milestones (attempt; report blockers honestly)

| ID | Item | Why capability-dependent |
|---|---|---|
| C-01 | ETW verification of system-call/context-switch behaviour | Controlling ETW sessions needs administrator rights or membership of the Performance Log Users group; the NT Kernel Logger needs administrator rights (Microsoft StartTrace documentation). Normal runtime must not need admin, so ETW runs are a separate, optional verification step. |
| C-02 | Windows I/O Ring support on *other* machines | **Verified on the author's laptop** (build 26300: version 400, READ supported, 4 reads in one `SubmitIoRing` call, no user-mode emulation). It is now core work as S-21 / M10B, but every run must probe again and fall back to OVERLAPPED/IOCP where rings or the READ operation are missing. |

### 2.3 Optional scope (only after core validation)

| ID | Item |
|---|---|
| O-01 | Dependency-aware file I/O (ordering constraints between file operations) |
| O-02 | Fairness between multiple flows |
| O-03 | More than one producer or consumer |

### 2.4 Out of scope

New OS or kernel, kernel drivers, CPU scheduling, universal syscall interception, raw undocumented syscall-number invocation, WSL/Docker/databases/GPU/cloud, remote (non-loopback) networking, hard real-time guarantees, exactly-once delivery across arbitrary crashes.

## 3. Key terms (short; full glossary in beginner_guide.md)

- **Transport** — the mechanism that carries bytes between the two processes: `pipe`, `socket` (loopback TCP), `shm` (shared memory).
- **Frame** — one message plus a fixed 40-byte header (architecture.md §4).
- **Batch** — several frames handed to the transport in one submission.
- **Maximum intentional wait (w)** — the longest time the sender deliberately holds the oldest message hoping to fill a batch.
- **Eligible outstanding I/O depth (d)** — how many *independent* asynchronous operations may be in flight at once. Ordered byte-stream sends always use d = 1 per stream.
- **Notification strategy (n)** — how the receiver is woken (shared memory only; kernel transports notify implicitly).
- **Migration** — switching transport during a run, at an agreed drain boundary.
- **Epoch** — a counter that increases by one at each committed migration.

## 4. System context

```
+---------------------- one Windows user session, no admin --------------------+
|                                                                              |
|  Producer process (parent)                    Consumer process (child)       |
|  +--------------------------+   control      +--------------------------+    |
|  | application (log source) |<-------------->| application (log parser) |    |
|  | KERNIVEX sender          |  named pipe    | KERNIVEX receiver        |    |
|  |  - batcher (DRAB, ...)   |                |  - frame validator       |    |
|  |  - controller (JACO-X)   |   data         |  - feedback reporter     |    |
|  |  - transport endpoint    |===============>|  - transport endpoint    |    |
|  +--------------------------+ pipe|socket|shm +--------------------------+    |
|                                                                              |
|  kernivex_bench.exe / kernivex_demo.exe  --JSON-->  scripts  -->  dashboard   |
+------------------------------------------------------------------------------+
```

The producer is the decision-maker. The consumer reports feedback (queue length, service rate, latency summaries) over the independent control channel.

## 5. Configuration vector and objective (summary)

`x = (transport t, batch size b, maximum intentional wait w, eligible outstanding I/O depth d, notification strategy n)`

JACO-X minimises a normalised weighted cost

`J(x) = w_L·L99(x) + w_S·S(x) + w_C·C(x) + w_M·M(x) + w_D·D(x) + w_R·R(x_cur→x)/H + w_U·U(x)`

where L99 is predicted P99 latency, S submission and notification cost, C CPU time, M application buffer memory, D soft-deadline miss rate, R migration/reconfiguration cost amortised over a fixed horizon H, and U an uncertainty penalty. Every term is normalised by a reference configuration's value. Only past observations and offline calibration are used — **no future information**. Full definition: algorithms.md §5.

## 6. Command-line interface contract

General rules (all executables):

- `--help` prints usage to **stdout** and exits 0.
- With `--json`, **stdout contains exactly one JSON document** and nothing else. All logs go to **stderr**.
- Unknown or unsupported options, or out-of-range values, are rejected with a message on stderr and **exit code 2**. No option is silently ignored.
- Every run has a bounded runtime (`--timeout-s`, default 120 s); on timeout the run stops cleanly and exits 4.
- Numeric values are decimal integers.

### 6.1 `build\kernivex_bench.exe` — benchmark tool

Required options from MASTER_SPEC:

| Option | Values | Default | Meaning |
|---|---|---|---|
| `--mode` | `static` \| `fixed` \| `queue-adaptive` \| `drab` \| `threshold-migration` \| `camo` \| `independent` \| `jaco` \| `predictive` \| `jaco-x` | `static` | Policy under test (algorithms.md §6) |
| `--transport` | `pipe` \| `socket` \| `shm` | `pipe` | Transport; for migration-capable modes it is the **starting** transport |
| `--workload` | `steady` \| `bursty` \| `mixed` \| `alternating` \| `deadline` \| `slow-consumer` | `steady` | Workload generator (testing.md §4) |
| `--messages` | 1 – 10 000 000 | 100 000 | Number of application messages |
| `--size` | 1 – 16 344 | 256 | Payload bytes per message (a full frame = payload + 40-byte header ≤ 16 KiB). For `mixed`, the maximum size. |
| `--batch` | 1 – 128 | 16 | Batch size for `fixed`; initial batch size for adaptive modes |
| `--seed` | 0 – 2^63−1 | 1 | Random seed for the workload |
| `--deadline-us` | 0 – 10 000 000 | 1000 | Soft per-message deadline in microseconds (0 = no deadline) |
| `--json` | flag | off | Emit the result JSON on stdout |

Additional documented options (allowed by MASTER_SPEC; planned):

| Option | Values | Default | Meaning |
|---|---|---|---|
| `--exec` | `sync` \| `iocp` | `sync` | Execution mode for pipe/socket/file I/O. `sync` preserves baseline semantics. |
| `--max-wait-us` | 0 – 100 000 | 0 for `static`, 500 otherwise | Maximum intentional wait (initial value for adaptive modes) |
| `--queue-depth` | 1 – 16 | 1 | Maximum eligible outstanding depth for independent operations |
| `--notify` | `per-message` \| `per-batch` \| `sleep-flag` \| `grouped` | `sleep-flag` | Notification strategy for `shm`. Rejected with exit 2 if combined with `--transport pipe` or `socket` in a mode that never migrates (`static`, `fixed`, `queue-adaptive`, `drab`), because those transports notify through the kernel. |
| `--consumer-delay-us` | 0 – 100 000 | 0 (`slow-consumer` default 50) | Extra service time per message at the consumer |
| `--calibration` | path | `benchmarks\calibration\default.json` | Calibration table for model-based modes |
| `--timeout-s` | 1 – 3600 | 120 | Hard bound on run time |
| `--probe-capabilities` | flag | off | Print the capability report (Windows build, I/O ring support, ETW access, high-resolution timer) and exit |
| `--verbose` | flag | off | More detail on stderr |

### 6.2 `build\kernivex_demo.exe` — log-processing demo

| Option | Values | Default | Meaning |
|---|---|---|---|
| `--input` | path | — | Read log lines from this file |
| `--generate-lines` | 1 – 5 000 000 | 200 000 | Generate synthetic log lines instead (bounded, ~10–100 MiB) |
| `--mode`, `--transport`, `--seed`, `--exec`, `--timeout-s`, `--json` | as above | | |

Exactly one of `--input` or `--generate-lines` may be given (if neither, `--generate-lines 200000`). The demo prints a summary (line counts by severity, top status codes, bytes processed, completeness checksum, latency summary).

M11 implementation choice: LF/CRLF record boundaries preserved; final unterminated record accepted. Empty files, more than 5,000,000 records and any record longer than the frame payload cap (16,344 bytes including line ending) are rejected. Recognized format `INFO status=200 latency_us=42 request=1`; unknown fields are counted rather than silently dropped. File-only `--file-backend iocp|ioring` (default prefer ring with safe IOCP fallback), `--queue-depth 1..16` (adaptive read-depth cap, default 8); ordered IPC depth stays 1. Demo accepts the existing `--batch`, `--max-wait-us`, `--deadline-us`, `--notify` controls, and M12 mode `drab`. These are implemented, not yet native-verified at this checkpoint.

### 6.3 Python tools

| Command | Meaning |
|---|---|
| `python scripts\run_benchmarks.py --profile smoke\|standard\|full --repeats N [--output DIR]` | Runs `kernivex_bench.exe` **one benchmark at a time**, saving raw JSON to `results\raw\<timestamp>\` |
| `python scripts\analyze_results.py --input DIR --output DIR` | Summarises raw JSON into small CSV/JSON/Markdown files under `results\curated\` |
| `python dashboard\app.py [--port 5000]` | Serves the dashboard on **127.0.0.1 only** |

### 6.4 Exit codes

| Code | Meaning |
|---|---|
| 0 | Success (and, for benchmark/demo runs, integrity verified) |
| 1 | Runtime error (Win32 failure, peer closed unexpectedly, resource exhausted) |
| 2 | Usage error (unknown option, bad value, unsupported combination) |
| 3 | Integrity failure (sequence gap, duplicate, reorder or checksum mismatch) |
| 4 | Timeout (bounded runtime exceeded) |
| 5 | Requested capability unsupported on this machine |
| 6 | Migration commit ambiguous — failed closed (migration_protocol.md §6) |

### 6.5 Result JSON (schema `kernivex.bench.v1`, draft)

```json
{
  "schema": "kernivex.bench.v1",
  "status": "ok",
  "config": {"mode": "drab", "transport_start": "pipe", "workload": "bursty",
             "messages": 100000, "size": 256, "batch": 16, "seed": 1,
             "deadline_us": 1000, "exec": "sync"},
  "integrity": {"received": 100000, "gaps": 0, "duplicates": 0,
                "reorders": 0, "checksum_ok": true},
  "latency_us": {"p50": null, "p95": null, "p99": null, "max": null},
  "throughput_msgs_per_s": null,
  "deadline_misses": null,
  "cpu_ms": {"producer": null, "consumer": null},
  "memory": {"app_buffer_peak_bytes": null, "private_bytes_peak": null,
             "working_set_peak_bytes": null, "handle_count_peak": null},
  "counts": {"logical_messages": null, "win32_calls": null,
             "submissions": null, "completions": null,
             "notifications": null, "wakeups": null,
             "nt_syscalls": "unavailable", "context_switches": "unavailable"},
  "migration": {"count": null, "rollbacks": null, "pause_us_total": null},
  "controller": {"decisions": null, "overhead_us_total": null},
  "capabilities": {"windows_build": null, "ioring": null, "etw": null},
  "build": {"compiler": null, "build_type": "Release", "git_commit": null}
}
```

`null` above marks values that will be filled by real measurements. Metrics that cannot be measured reliably are reported as the string `"unavailable"` — **never estimated** (for example, NT syscall counts without a working ETW session).

## 7. Resource and safety limits

| Limit | Value |
|---|---|
| Application-owned buffer budget | 32 MiB per process by default (accounted separately from private bytes, working set and kernel resources) |
| Maximum frame | 16 KiB (16 384 bytes including the 40-byte header) |
| Producers/consumers | 1 producer, 1 consumer initially |
| Concurrency | One benchmark at a time; compile with at most 2 parallel jobs (1 if memory is short) |
| Generated files | 10–100 MiB, written under `data\generated\` (git-ignored) |
| Timeouts | Every wait has a bounded timeout; shutdown/cleanup is bounded |
| Privileges | Normal user; no admin for normal runtime |
| Build definitions | `_WIN32_WINNT=0x0A00`, **`NTDDI_VERSION=0x0A00000C`** (0x0A00000B broke `ioringapi.h` with SDK 10.0.26100.0 — verified by the author) |
| Security | Session-specific object names, current-user-only access control, peer validation, input/limit validation (architecture.md §10) |

## 8. Eight-week tentative roadmap

Week 1 starts Thursday 17 December 2026. Each milestone ends with the author's local evidence; a milestone is never marked done without it. Adding M10B made weeks 5–8 denser; slippage is likely and is managed by the cut lines below (risk R-09).

| Week | Dates (tentative) | Milestones | Exit evidence |
|---|---|---|---|
| 1 | 17–23 Dec 2026 | **M00** specification · **M01** CMake/Ninja skeleton, `--help`, capability probe · **M02** core utilities (RAII handles, QPC clock, CLI parser, JSON writer, errors) + unit-test harness | Clean build log; `ctest` output; probe JSON |
| 2 | 24–30 Dec | **M03** frame codec, CRC-32, buffer pool, bounded queue, budget accounting · **M04** process lifecycle, secure session, control channel · **M05** named-pipe transport (sync) | Unit + integration tests pass; integrity on 10⁵ messages |
| 3 | 31 Dec–6 Jan 2027 | **M06** loopback TCP transport · **M07** shared-memory SPSC ring with events (no missed wakeups) · **M08** instrumentation, histogram, workloads, `static`/`fixed` modes, JSON output | All three transports pass integrity; first smoke JSON |
| 4 | 7–13 Jan | **M09** fixed + queue-adaptive batching, grouped notifications · **M10** OVERLAPPED/IOCP mode + cancellation · **M11** log-processing demo | IOCP tests; demo summary with completeness checksum |
| 5 | 14–20 Jan | **M10B** adaptive I/O Ring read submission batching for the file-read stage (probe + fallback) · **M12** DRAB (uses measured timer overshoot) | Ring vs IOCP read tests; DRAB controller tests |
| 6 | 21–27 Jan | **M13** migration protocol + `threshold-migration` + fault-injection tests · **M14** CAMO · **M15** calibration, forecaster, uncertainty | Migration tests for all transport pairs; rollback test; calibration file |
| 7 | 28 Jan–3 Feb | **M16** independent policies, reactive and predictive JACO · **M17** JACO-X + queue-depth and notification ablations · **M18** benchmark runner + analyzer + curated results | Controller unit tests; standard-profile results |
| 8 | 4–10 Feb | **M19** ETW verification (capability-dependent; needs elevation or Performance Log Users) · **M20** dashboard · **M21** full evaluation, final docs, viva preparation | ETW report or documented blocker; full-profile results; final status document |

**Cut lines if behind schedule** (agreed with the author before applying): first drop optional scope (O-01..O-03); then reduce M10B to fixed-depth ring reads (no adaptive depth) while keeping its probe and fallback; then reduce the `full` profile to `standard`; never drop integrity tests or the honesty rules.

## 9. Platform risks

| # | Risk | Likelihood | Impact | Mitigation |
|---|---|---|---|---|
| R-01 | ETW session control needs admin / Performance Log Users; NT Kernel Logger needs admin | High | Syscall and context-switch counts unavailable | Separate optional ETW run; report `"unavailable"` otherwise; document blocker |
| R-02 | I/O ring behaviour differs on other machines or runs (Microsoft says capability results must not be assumed to stay the same between processes) | Medium | M10B unavailable elsewhere | Probe at every start; READ-only use; OVERLAPPED/IOCP fallback; never assume untested ring operations (write, flush) work |
| R-03 | Timer overshoot: a 1000 µs high-resolution timer wait measured 1566–2013 µs (median 1927 µs) on the author's laptop | High (measured) | Short intentional waits and deadline guards are late | Calibrate the overshoot at start-up; DRAB/JACO-X use the measured value; do not rely on the waitable timer for waits under ~1 ms |
| R-04 | Only 8 GB RAM | High | Builds or benchmarks run out of memory | `--parallel 2` (or 1); 32 MiB buffer budget; one benchmark at a time; close other apps |
| R-05 | Antivirus scanning, background updates, thermal throttling, power-plan changes | High | Noisy timing | Repeats, medians and spread; record power plan; plug in charger; note anomalies |
| R-06 | Loopback socket blocked or prompted by firewall/security software | Low–Medium | Socket transport fails | Bind 127.0.0.1 only; report exact error; document |
| R-07 | Shared-memory memory-ordering or missed-wakeup bugs | Medium | Hangs or corruption | Interlocked operations, sleep-flag protocol, stress tests with timeouts |
| R-08 | Migration races | Medium | Lost/duplicated messages | Drain boundary, epochs, fault-injection tests, fail-closed rule |
| R-09 | Scope too large for 8 weeks | High | Unfinished features | Strict milestone gates, cut lines above |
| R-10 | Cross-process latency timestamps | Low | Wrong latency | Use QueryPerformanceCounter in both processes; validate in M02 with a ping-pong test before relying on it |
| R-11 | Toolchain version differences; very new CMake 4.x drops compatibility with old policy versions; a 32-bit (x86) developer shell builds the wrong architecture; two Python installs (`py` 3.14 vs `python` 3.10) | Medium | Build errors or wrong binaries | Versions recorded in development_status.md; root CMakeLists checks for x64; always open the x64 developer shell; one virtual environment created with an explicit Python version |

## 10. Verification policy

- Status words used everywhere: **PASS**, **FAIL**, **UNSUPPORTED** (capability absent), **UNTESTED**, **BLOCKED** (cannot proceed without a decision or resource), **UNVERIFIED** (designed or written, no local evidence).
- Only the author's local Windows output counts as evidence. Any check done in the assistant's Linux sandbox is labelled "sandbox check" and never counts as Windows verification.
- Benchmarks are never fabricated; curated results come only from `results\raw` files the author produced.

## 11. Open questions for the author

1. ~~Course code~~ — resolved: **CSE323**.
2. ~~Windows build~~ — resolved: Windows 11 Pro, build 26300 (I/O ring API expected; operation support probed in M01).
3. ~~Toolchain versions~~ — resolved and recorded in development_status.md §4.
4. **Still open:** whether faculty require genuine multi-operation kernel submission batching. Evidence now available: on the author's laptop four reads were submitted with one `SubmitIoRing` call and Windows reports no user-mode emulation (environment_report.md §4). M10B is planned regardless; if faculty require it, its priority rises and its cut line is removed.
5. ~~Algorithm names~~ — resolved: DRAB = Deadline and Resource-Aware Adaptive Batching; CAMO = Cost-Aware Migration Optimization; JACO-X = Predictive Joint Adaptive Communication Optimization (algorithms.md).
6. Repository license — deferred by the author.
