# KERNIVEX — Testing, Benchmark and Ablation Plan

Version 0.7 (M07) · 17 December 2026 · Author laptop: M02 77/77 and M03 **98/98** passed; M03 cases 21/21 repeated three times (4.90 s) and full suite 7.25 s. Managed-workspace 96/98 recorded separately in development_status.md §13. M04 locally verified 118/118 (11.06 s), all 20 cases repeated three times (15.19 s); M05–M07 expect 133 total, native verification pending.

## 1. Rules

1. Tests are never weakened to make them pass. A failing test means the code (or the requirement) is wrong; any change to a test is explained in `development_status.md`.
2. Only the author's local Windows output counts as evidence. Results are recorded as **PASS / FAIL / UNSUPPORTED / UNTESTED / BLOCKED**.
3. Every test has a timeout; a hang is a FAIL.
4. Integration tests run with a normal (non-admin) user.
5. Correctness tests run before any benchmark; a benchmark run with any integrity error is **invalid** and excluded (and reported).

## 2. Test layers and CTest labels

| Layer | Label | Runs in | Typical time |
|---|---|---|---|
| Unit | `unit` | one process, no I/O | seconds |
| Integration | `integration` | two real processes, real transports | < 1 min |
| Migration | `migration` | two processes, live switching, fault injection | < 2 min |
| CLI | `cli` | runs the executables, checks exit codes/JSON | < 1 min |
| Slow/stress | `slow` | longer runs, run before milestone sign-off | minutes |

Planned commands (from the repository root, after M01):

```powershell
ctest --test-dir build --output-on-failure -L unit
ctest --test-dir build --output-on-failure -L "integration|migration|cli"
ctest --test-dir build --output-on-failure            # everything
```

## 3. Test inventory (requirement traceability)

### 3.1 Unit tests

| ID | What it checks | Requirements |
|---|---|---|
| T-UNIT-01 | Frame header encode/decode round-trip; field offsets match architecture.md §4 | FR-10 |
| T-UNIT-02 | Payload > 16 344 bytes rejected at the API | FR-11 |
| T-UNIT-03 | Bad magic/version/length/reserved/CRC each rejected with the right error | FR-12, NFR-08 |
| T-UNIT-04 | Parser reassembles frames split at every byte position | FR-13 |
| T-UNIT-10 | SHM ring index maths, wrap-around, full/empty, invariants SHM-I1..I6 (single process, two threads) | FR-22 |
| T-UNIT-11 | Sleep-flag protocol: 10⁶ hand-offs with random delays, zero late wake-ups | FR-24 |
| T-UNIT-20 | Fixed batcher: each flush trigger fires correctly; order preserved | FR-30, FR-33 |
| T-UNIT-21 | Queue-adaptive batcher flushes queued messages with w = 0 | FR-31 |
| T-UNIT-22 | DRAB on synthetic latency traces: halving on violation, bounded b/w, deadline guard | FR-32 |
| T-UNIT-23 | Bounded queue: blocking with timeout, WouldBlock, no silent drops | FR-34 |
| T-UNIT-24 | Buffer pool: never exceeds budget; acquire/release balance | FR-35 |
| T-UNIT-25 | Timer-overshoot calibration produces a bounded estimate from synthetic and real samples | FR-36 |
| T-UNIT-30 | OVERLAPPED operation lifecycle cannot reuse a buffer before RETIRED (debug assertions) | FR-41 |
| T-UNIT-31 | Ordered-stream sender refuses a second outstanding send | FR-43 |
| T-UNIT-32 | Depth controller keeps 1 ≤ d ≤ 16 and never exceeds d in flight | FR-44 |
| T-UNIT-40 | Threshold-migration policy with hysteresis on synthetic rate traces | FR-54 |
| T-UNIT-41 | CAMO: approves only when conservative benefit > (1+κ)·cost for k intervals; respects cooldown | FR-55 |
| T-UNIT-50 | Holt forecaster on known series (constant, linear ramp, step) | FR-60 |
| T-UNIT-51 | **Causality test:** changing future samples of a trace does not change any past decision | FR-60, NFR-12 |
| T-UNIT-52 | Residual-quantile interval covers about 90% on a stationary synthetic series | FR-61 |
| T-UNIT-53 | Feasible-set generation obeys all rules in algorithms.md §5.1; size ≤ 1 344 | FR-62 |
| T-UNIT-54 | J(x) normalisation and weights computed as specified on hand-checked examples | FR-62 |
| T-UNIT-55 | Hysteresis: no change unless better by h for k intervals | FR-62 |
| T-UNIT-56 | FALLBACK when forecaster not ready, calibration missing or k_t out of bounds | FR-62 |
| T-UNIT-60 | Counters increment exactly once per event and are never mixed | FR-70, NFR-11 |
| T-UNIT-61 | Histogram percentiles within 1% of exact percentiles on random data | FR-71 |
| T-UNIT-70 | Same seed → identical generated message stream (hash) | NFR-13 |

### 3.2 Integration tests

| ID | What it checks | Requirements |
|---|---|---|
| T-INT-01 | Spawn child, handshake, clean shutdown | FR-01, FR-02 |
| T-INT-02 | Handshake timeout when child never answers | FR-02 |
| T-INT-03 | A foreign process connecting to the control pipe is rejected (PID mismatch) | FR-03, NFR-08 |
| T-INT-04 | Child ignores SHUTDOWN → bounded termination, error reported | FR-04 |
| T-INT-05 | Child killed mid-run → producer detects and exits 1 without hanging | FR-05 |
| T-INT-06 | Corrupted frame injected (test hook) → exit 3 | FR-12 |
| T-INT-07 | Partial reads/writes under tiny buffer sizes | FR-13 |
| T-INT-08 | 10⁵ messages, sequence 1..n exactly | FR-14 |
| T-INT-10 | Pipe transport end-to-end integrity, every workload | FR-20 |
| T-INT-11 | Socket transport end-to-end; wrong token rejected; listener closed | FR-21, NFR-08 |
| T-INT-12 | SHM transport end-to-end, every notification strategy | FR-22 |
| T-INT-13 | Same integrity suite on all three transports | FR-23 |
| T-INT-14 | SHM consumer sleeping/waking under bursty load; zero late wake-ups | FR-24 |
| T-INT-15 | Slow consumer → backpressure, memory within budget | FR-34, NFR-04 |
| T-INT-16 | `--timeout-s 2` on a long run → exit 4 within ~2 s + cleanup bound | NFR-05 |
| T-INT-20 | IOCP mode end-to-end on pipe, socket and file reads | FR-40 |
| T-INT-21 | IOCP stress: buffers never reused early (debug fill patterns + CRC) | FR-41 |
| T-INT-22 | Cancel during in-flight I/O → bounded cleanup, all completions retired | FR-42 |
| T-INT-30 | CPU, memory and handle metrics present and plausible | FR-72 |
| T-INT-31 | Handle count after run returns to baseline | NFR-07 |
| T-INT-40 | Demo: producer and consumer completeness checksums match | FR-75 |
| T-INT-50 | All integration tests run from a non-elevated prompt | NFR-03 |

### 3.3 Migration, CLI, capability, performance and tool tests

| ID | What it checks | Requirements |
|---|---|---|
| T-MIG-01..06 | Live migration for all six ordered transport pairs under load | FR-14, FR-50 |
| T-MIG-07 | Failure injected at each pre-commit step → rollback, full integrity | FR-51 |
| T-MIG-08 | COMMIT_ACK dropped → fail closed, exit 6 | FR-52 |
| T-MIG-09 | Slow consumer during migration → bounded memory | FR-53 |
| T-MIG-10 | ≥ 100 migrations in one run → no leaks | NFR-07 |
| T-CLI-01 | `--help` exits 0 and prints usage on stdout | FR-74 |
| T-CLI-02 | `--json` stdout parses as exactly one JSON document; logs only on stderr | FR-74, NFR-15 |
| T-CLI-03 | Every `--mode`, `--transport`, `--workload` value accepted | FR-63, FR-74 |
| T-CLI-04 | Unknown option, bad value, out-of-range value, bad combination → exit 2 | FR-74 |
| T-CLI-05 | Exit codes 0–6 produced in their defined situations | FR-74 |
| T-CAP-01 | ETW run (elevated or Performance Log Users) gives attributed counts with lost-event count; otherwise reported UNSUPPORTED | FR-73 |
| T-CAP-02 | I/O ring probe reports support correctly; file reads via ring match normal reads byte-for-byte | FR-45 |
| T-RING-01 | M10B: N reads queued and submitted with one `SubmitIoRing` call (N = 1, 4, 16, 64) all complete; data identical to normal reads | FR-45 |
| T-RING-02 | M10B: adaptive reads-per-submission stays within its bounds and never exceeds the submission queue size | FR-45 |
| T-RING-03 | M10B: ring buffers are not reused before their completion is popped (debug fill patterns) | FR-45, FR-41 |
| T-RING-04 | M10B: forced "ring unavailable" path falls back to OVERLAPPED/IOCP with identical output | FR-46 |
| T-PERF-01 | Calibration sweep produces a valid calibration JSON | FR-64 |
| T-PERF-02 | Peak application buffer memory ≤ budget in all benchmark runs | NFR-04 |
| T-PERF-03 | Controller overhead reported for all adaptive modes | NFR-14 |
| T-PERF-04 | Timer overshoot measured at start-up is recorded in every benchmark result | FR-36 |
| T-TOOL-01 | Runner executes a smoke profile sequentially and stores raw JSON | FR-76 |
| T-TOOL-02 | Analyzer output matches hand-computed medians on a tiny fixture | FR-77 |
| T-TOOL-03 | Dashboard listens on 127.0.0.1 only and renders curated results | FR-78 |

### 3.4 M01 automated tests — **PASS: 40/40 on 16 Dec 2026 (local, 2.51 s)**

| Label | Count | Tests |
|---|---|---|
| `unit` | 11 | JSON escaping and writer, CLI parsing (supported, unknown, not-yet-implemented, value on a flag, stray word), UTF-8 round trip, Win32 error text, probe status names, C++/CMake test-list consistency |
| `capability` | 12 + 1 | one test per library core probe (11) plus a whole-report test; plus `standalone_capability_probe` (also labelled `standalone`) running `build\capability_probe.exe` |
| `optional` | 1 | library I/O ring probe: passes if supported or unsupported, fails only if it reports "failed" |
| `cli` | 15 | `kernivex_bench` and `kernivex_demo`: help, version, no action, unknown option, planned option, value on a flag, `--json` without probe, probe text, probe JSON (one JSON document, x64, 11/11 core, optional ioring present) |

Total: **40** CTest tests. Run with `ctest --test-dir build --output-on-failure`.

## 4. Workloads (`--workload`)

All are generated incrementally (no huge in-memory arrays) from `--seed` with a fixed pseudo-random generator, so the same binary + seed reproduces the same message stream. Rates are targets; the achieved rate is measured and reported.

| Workload | Definition (defaults) | Stresses |
|---|---|---|
| `steady` | Poisson arrivals at 20 000 msg/s, fixed size `--size` | baseline behaviour |
| `bursty` | On/off: 50 ms at 100 000 msg/s, then 200 ms at 1 000 msg/s, period lengths jittered by seed | adaptation speed, over-reaction |
| `mixed` | 20 000 msg/s; sizes 64 / 512 / 4 096 / `--size` with probabilities 0.4 / 0.3 / 0.2 / 0.1 | size-dependent transport costs |
| `alternating` | 1 s phases alternating (2 000 msg/s, 64 B) and (50 000 msg/s, `--size`) | migration decisions, forecasting after shifts |
| `deadline` | `steady` with every message carrying deadline `--deadline-us` | deadline guard, miss rate |
| `slow-consumer` | `steady` with consumer service delay `--consumer-delay-us` (default 50 µs) | backpressure, bounded memory |

## 5. Benchmark plan

### 5.1 Procedure

1. Plug in the charger; select the same Windows power mode for all runs (recorded); close heavy applications; one benchmark at a time.
2. Build Release. Record Windows build, CPU model, RAM, compiler and CMake versions, git commit.
3. Calibrate on calibration seeds (1000–1999) → `benchmarks/calibration/<machine>.json`.
4. Run profiles with evaluation seeds (1–999). Each run: warm-up 10% of messages (excluded from statistics), then measurement.
5. Discard and report any run with an integrity error or timeout; never silently re-run.

### 5.2 Profiles (`scripts/run_benchmarks.py --profile smoke|standard|full`)

| Profile | Purpose | Messages per run | Repeats (default) | Matrix |
|---|---|---|---|---|
| `smoke` | "does everything run?" | 10 000 | 1 | every mode × `steady` + `bursty`, size 256 |
| `standard` | main results | 100 000 | 5 | every mode × every workload, sizes 256 and 4 096 |
| `full` | final report | 500 000 | 10 | standard matrix + `--exec iocp` + ablations + weight sensitivity |

The profile files will live in `benchmarks/profiles/` and record exact parameters.

### 5.3 Metrics and statistics

- Per run: P50/P95/P99/max latency, throughput, CPU ms (both processes), deadline-miss %, application buffer peak, submissions/notifications per message, migrations, rollbacks, migration pause, controller overhead, model prediction error.
- Per (mode, workload, size): **median across repeats** with interquartile range; P99 is the primary metric.
- Comparisons are **paired by seed** (same seeds for every mode). Report the median paired difference and a bootstrap 95% confidence interval (analyzer, standard library only). With 5–10 repeats, conclusions are stated cautiously; "no significant difference" is a valid result.

## 6. Baselines and ablations

### 6.1 Policy comparison (research question)

static (×3 transports) · best fixed calibrated · queue-adaptive · threshold-migration · DRAB · CAMO · independent · reactive JACO · predictive JACO · **JACO-X**. Definitions: algorithms.md §6.

Key comparisons: **independent vs jaco** (does joint selection help?), **jaco vs predictive** (does prediction help?), **predictive vs jaco-x** (does uncertainty help?), **jaco-x vs best fixed** (is adaptation worth its overhead?).

### 6.2 Ablations of JACO-X

| Ablation | Change | Isolates |
|---|---|---|
| A1 no-prediction | use last observed λ | prediction |
| A2 no-uncertainty | w_U = 0 and CAMO uses λ̂ instead of λ_lo | uncertainty |
| A3 no-depth | d fixed at 1 | eligible outstanding depth |
| A4 no-notify | n fixed at `per-batch` | notification strategy |
| A5 no-migration | transport fixed at start | transport switching |
| A6 no-hysteresis | h = 0, k = 1 (no 5 percent margin, no 3-window streak for local changes; CAMO's migration admission stays) | stability mechanisms |
| A7 weight sensitivity | each weight ×0.5 and ×2 one at a time | robustness of J |

## 7. Evidence capture procedure (for the author)

```powershell
New-Item -ItemType Directory -Force logs | Out-Null
cmake --build build --parallel 2 2>&1 | Tee-Object -FilePath logs\build.txt
ctest --test-dir build --output-on-failure 2>&1 | Tee-Object -FilePath logs\ctest.txt
```

`logs\` is git-ignored. Paste the relevant output into the chat; the assistant summarises it into `development_status.md`. Small curated copies may be saved in `results\curated\evidence\` (committed).

## 8. Code-review checklist (run at each milestone)

- [ ] Only documented Win32 APIs; no undocumented syscall numbers; no `WaitOnAddress` across processes.
- [ ] Every HANDLE/SOCKET/view owned by an RAII type; no raw `CloseHandle` outside wrappers.
- [ ] Every wait has a timeout; every queue has a capacity.
- [ ] No buffer/OVERLAPPED reuse before retirement; one outstanding send per ordered stream.
- [ ] All external input (frames, CLI, files, shared-memory header) validated with limits.
- [ ] Policies read only past observations.
- [ ] Counters are not mixed; unavailable metrics reported as `"unavailable"`.
- [ ] No admin requirement; no security feature disabled.

### 3.5 M02 automated tests (**PASS locally, 37/37, 17 Dec 2026**)

37 new CTest tests; expected total **77**. Labels: `unit;m02` (25), `os;m02` (10, use real Windows objects), `cli;m02` (2). Run only the M02 tests with `ctest --test-dir build -L m02 --output-on-failure`.

| Group | Tests | What they prove |
|---|---|---|
| RAII | unit_handle_move_transfers_ownership, unit_handle_empty_and_invalid_values, unit_handle_reset_to_same_value_is_noop, os_handle_close_destroys_named_event, os_handle_release_keeps_object_open, os_handle_count_returns_to_baseline, os_mapped_view_unmaps_memory, os_socket_close_and_winsock_session | move-only ownership; empty/invalid values; no self-close; real destruction of kernel objects, views and sockets; no handle leak |
| Clock | unit_clock_conversions_exact, unit_clock_negative_and_truncation, unit_clock_overflow_and_invalid_frequency, os_clock_frequency_and_monotonic, os_qpc_cross_process_ping_pong | exact conversions; negative durations; overflow detection; cross-process ordering |
| Errors | unit_error_win32_and_winsock, unit_error_hresult_kept_separate, os_error_last_error_captured_immediately, unit_error_exit_codes_and_result | domains, original codes, immediate capture, exit codes, `Result<T>` |
| CLI | unit_cli_string_and_integer_values, unit_cli_integer_bounds_and_overflow, unit_cli_missing_and_invalid_values, unit_cli_duplicate_conflict_and_positional, unit_cli_legacy_flags_behaviour_kept, cli_bench_duplicate_option, cli_demo_duplicate_option | value parsing and all rejection cases; M01 messages kept |
| JSON | unit_json_invalid_state_transitions, unit_json_completion_validation, unit_json_numbers_nesting_and_escaping | invalid states detected; completeness; numbers locale-independent |
| Logging | unit_log_format_and_sanitize, unit_log_level_filtering_and_sink, unit_log_thread_safety | format, sanitizing, truncation on a UTF-8 boundary, levels, concurrency |
| Async ownership | unit_op_valid_lifecycle, unit_op_invalid_transitions_and_duplicates, unit_op_cancel_is_not_retirement, unit_registry_lookup_release_and_capacity, unit_registry_shutdown_quarantines_in_flight, os_op_real_cancel_of_pending_connect, os_op_real_overlapped_file_read | legal/illegal transitions, duplicate completions, cancel ≠ retirement, owner lookup, never freeing in-flight operations, quarantine at shutdown deadline, with real Windows operations |

All M02 tests have CTest timeouts (30 s unit, 60 s os) and every internal wait is bounded (5 s).

## M04 verification (author execution passed)

Run `ctest --test-dir build -L m04 --repeat until-fail:3 --output-on-failure` and then the full suite. Expected 20 new cases and 118 total (standard options). T-INT-01: real session and repeated-session tests. T-INT-02: handshake timeout. T-INT-03: reject foreign PID. T-INT-04: ignored shutdown, observe actual owned child termination. T-INT-05: child exit before connection and unexpected exit after READY. Control-channel fragment/CRC/version/sequence, DACL, budget, startup failure and cancellation tests provide supporting coverage; data-plane-specific requirements remain pending M05+. Test-only fault injection is in `tests/test_m04_session.cpp`, never in the production consumer. The emergency process-fatal branch for an operation that cannot be retired is not claimed execution-tested. All prior CTest cases remain registered (version regexes updated for M04).


## M05–M07 verification (pending author execution)

One grouped transport checkpoint: 133 total = 118 previous + 15 new. Label `transport` selects all 15; `m05`, `m06`, `m07` select the individual mechanism cases. Each new case has a 150 s CTest timeout. Three long integrity tests are additionally labelled `slow`. Run the transport suite, then the full suite.

| Test cases | Coverage |
|---|---|
| m05_offer_and_feedback_contract | Offer validation and feedback serialization; new control types and channel rejection |
| m05_pipe_integrity_100k, m06_socket_integrity_100k, m07_shm_integrity_100k | Actual child process, deterministic variable-size data, 100,000 ordered messages each, CRC, count/checksum and cooperative shutdown |
| m05_pipe_first_instance_and_pid, m05_pipe_accept_and_read_timeout | First instance, foreign PID, bounded pending connect/read cancellation |
| m05_pipe_fragmentation_and_corruption, m05_pipe_reject_truncated_stream | Actual pipe byte writes, integrity failure and incomplete stream rejected |
| m06_socket_wrong_token, m06_socket_listener_closed, m06_socket_disconnect_and_timeout | TCP AUTH rejection, no second connection, bounded EOF/timeout |
| m07_shm_wrap_full_and_timeout, m07_shm_budget_collision_and_layout | Wraparound, full ring timeout, budget/collision/layout rejection |
| m07_shm_sleep_wakeup_stress | 20,000 transfers through a two-slot ring with delay on each side; zero late wakeups expected |
| m07_shm_detect_owned_child_exit | Kill only owned test child, detect failure and bounded cleanup |

M08 must exercise all workload modes and accurate latency/CPU statistics. M09 must cover per-message/per-batch/grouped notifications and the planned million-handoff stress. M10 must cover real asynchronous data-path IOCP. These are not silently replaced by the current tests.


## M08–M09 verification gate (native pending)

Expected 151 = 133 previous + 18 new tests; `ctest --test-dir build -L benchmark --output-on-failure` selects the 18. `m08` selects 10, `m09` selects 8. The 1-million-handoff test (`slow`) has a bounded 240-second CTest timeout (45 s internal per notification strategy), remaining new C++ tests 150/240 s. Each benchmark has an internal deadline. M07 passed locally 15/15 (3.34 s), 133/133 total (12.72 s), exit 0. Preserve all regressions.

| New cases | Purpose |
|---|---|
| m08_histogram_quantiles_and_bounds, m08_workloads_seed_and_bounds | Percentile error and max; seeded offered schedules, size limits and alternating phases |
| m08_measurement_wire_validation, m08_scoped_counter_delta | Reject malformed config/report, exact field serialization and scoped counter arithmetic |
| m08_bench_pipe_workloads, m08_bench_socket_workloads, m08_bench_shm_workloads | 18 actual producer/consumer sessions across all workloads, regenerate expected payload count/checksum, latency count and order, deadline misses and budget |
| m09_fixed_batch_limits, m09_queue_adaptive_backpressure | Real batches with 64 KiB encoded cap, queue-only adaptive under slow reader |
| m09_real_notification_modes, m09_shm_notification_million_handoffs | Four actual cross-process policy runs; total 1,000,000 same-process cross-thread handoffs over all four policies, batch 32 > ring 8, delays, exact sequences and wakeup checks |
| cli_bench_m08_json, cli_bench_m09_json, cli_bench_m08_timeout | Real JSON schema, successful counts, failure exit and no fake success |
| cli_bench_m08_invalid_size, cli_bench_m09_invalid_notify, cli_bench_m09_future_exec, cli_bench_m09_invalid_static_batch | Bounds, conflicting transport/notify, planned IOCP, static batch restrictions |

Native tests are not yet executed by the author. Measured output is not a research result until repeatable, controlled experiments in M18. Inspect JSON `counts.scope`, `memory.scope`, `offer_lag_us` and `elapsed_ns` before interpreting comparisons.


## M10–M10B verification gate

M09 native verification succeeded after the `platform.hpp` before `psapi.h` correction: 151/151, 16.81 s. Preserve those cases. New suite: 164 total, 13 added.

| Cases | Coverage |
|---|---|
| m10_pipe_iocp_benchmark, m10_socket_iocp_benchmark | Actual cross-process IOCP delivery; compare deterministic checksum/bytes against sync; GQCS completion counts, no event-reset data-path calls |
| m10_iocp_cancel_retires_pending_read | Real pipe read timeout, CancelIoEx, failed completion packet with ERROR_OPERATION_ABORTED, then reuse same storage for successful read |
| m10_file_depth_and_order, m10_file_empty_and_budget, m10_file_invalid_requests | Real disk reads at depths 1/2/4/8/16, final partial read, exact order, budget reclamation, invalid/overlapping offsets and buffers, elapsed deadline |
| m10_measurement_execution_wire | Version-2 IOCP flag, version-1 compatibility, rejection of invalid flag and SHM IOCP |
| m10b_ring_group_or_fallback | Actual ring reads or reported safe IOCP fallback, compare all bytes; native ring path requires 5 submissions for 20 reads, 20 CQEs |
| m10b_adaptive_file_order_and_limits, m10b_depth_controller | Both file backends, adaptive group bounds, exact file output, deterministic threshold rule |
| cli_bench_m10_pipe_iocp, cli_bench_m10_socket_iocp, cli_bench_m10_shm_rejects_iocp | Live CLI, success JSON, infeasible configuration rejection |

Run `ctest --test-dir build --output-on-failure`; record ring test details with `ctest --test-dir build -R m10b_ring_group_or_fallback -V`. All new C++ cases timeout 120 seconds, CLI cases use existing bounded CLI harness. Native gate pending. No kernel transitions measured.


## M11–M12 verification gate (expected 178 CTest cases)

Author M10B local gate: 164/164 passed, 18.41 s, native ring 20 reads/5 submissions/20 completions/0 fallback after SDK fix. Next:

```powershell
cmake -S . -B build-m09 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-m09 --parallel 2
.\build-m09\kernivex_bench.exe --version # 0.12.0 M12 required
ctest --test-dir build-m09 --output-on-failure --no-tests=error
ctest --test-dir build-m09 -R 'm11_file_order_ring_and_iocp|m12_timer_calibration' -V
```

New C++ tests: parser and summary wire, all line splits including max size and invalid oversized record, generated records across all three transports, file order and exact bytes on IOCP and preferred ring, empty/oversized input rejection, controller AIMD and guard, interval feedback wire and offer flags, actual consumer P99 feedback under deliberately impossible deadline (expected measured misses, not guaranteed deadlines), DRAB demo integration and native calibration. New CLI tests: actual demo JSON, conflicting source, invalid file-depth option, DRAB benchmark JSON. The no-argument demo test now checks the real default 200000 lines; future mode tests use `camo` instead of implemented modes. All old test names retained. No performance threshold asserts based on unverified speed. Portable four-test subset passed; native tests pending. Record file backend/end, fallback and actual timer margin. If ring fallback occurs, report it rather than claim ring run; M10B's previous native ring evidence remains separate.


### M13 native verification gate

```powershell
cmake -S . -B build-m09 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-m09 --parallel 2
# Stop on configure/build failure; do not test stale executables.
ctest --test-dir build-m09 --output-on-failure --output-log build-m09/M13-full.log
ctest --test-dir build-m09 -L m13 -V
```

Expect 191 total tests and 13 M13-labelled tests. The six ordered pair tests
use real separate processes and deterministic seeded message boundaries.
The rollback, lost ACK, slow consumer, repeated migration and threshold
tests check integrity and bounded behavior. A 100-migration test warms
libraries before sampling producer-process handles; permits +4 handles
for lazy OS/library initialization, not an assertion of system-wide or child
handle leak absence. Slow consumer test records actual would-block admissions
to the bounded queue. No result is certified until the user reports native
execution. A manual alternating test may not switch if measured offered
rate never crosses the provisional thresholds for three intervals.


### M14 native gate

After MSVC Release x64 configure/build succeeds:
```powershell
ctest --test-dir build-m09 -L m14 -V
ctest --test-dir build-m09 --output-on-failure --output-log build-m09/M14-full.log
```
Expect 7 M14-labelled tests and 198 total. Pure policy tests assert strict
benefit margin, consistent candidate for 3 observations, directed-pair
EWMA and cooldown cap/reset, invalid input, no double approval, and causal
lower-rate proxy. Real benchmark/demo tests verify integrity, bounded
buffers and matching decision/outcome totals. A zero migration count
can be correct if no eligible benefit; use positive synthetic gate inputs
to verify approval independent of the host timing. Manual benchmark
must be reported with actual observed counts; no comparison conclusion
before full experimental protocol.


### M15 native gate

Build Release and run all previous tests with the new tests:
```powershell
ctest --test-dir build-m09 -L m15 -V
ctest --test-dir build-m09 --output-on-failure --output-log build-m09/M15-full.log
python .\scripts\calibrate.py --self-test
python .\scripts\calibrate.py --bench .\build-m09\kernivex_bench.exe --output .\benchmarks\calibration\default.json --messages 6000 --seeds 1000
.\build-m09\kernivex_bench.exe --mode camo --transport pipe --workload alternating --messages 120000 --deadline-us 5000 --calibration .\benchmarks\calibration\default.json --json
```

Expected 7 M15-labeled and 205 total tests. Warm-up, exact horizon alignment,
coverage denominator, invalid samples, causal shift/ramp, strict parser,
prediction feasibility, eligible target exclusion and actual CAMO integration
are covered. Verify the sweep reports 32 profiles and 64 native successful
runs, then calibrated CAMO status ok, checksum and order integrity, model
calibrated-m15, forecast ready and error/coverage counts. Migration is not
mandatory. A single measured run is not a performance conclusion.
