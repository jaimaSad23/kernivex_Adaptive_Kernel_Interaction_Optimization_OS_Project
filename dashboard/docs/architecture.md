# KERNIVEX — Architecture

Version 1.0 (final) · 19 December 2026 · The design below was implemented through M20 and Stages A to C2. Where the code differs from the original sketch, the differences are listed in section 17 ("Implemented design: differences and additions"). The underlying Windows capabilities were verified by the standalone probe (docs/environment_report.md).
File and type names below are the original planned names; the implemented names are in `include/kernivex/` and any difference is recorded in section 17.

---

## 1. Design principles

1. **Correctness before speed.** Every optimization must keep FIFO order, integrity and completeness; tests prove it before benchmarks measure it.
2. **Layers depend only downwards.** A transport never knows about JACO-X; an algorithm never calls Win32 directly.
3. **Mechanism vs policy.** Mechanisms (transports, batcher, migration engine) do what they are told; policies (fixed, queue-adaptive, DRAB, threshold, CAMO, JACO variants) decide what to tell them. This is what makes fair baselines and ablations possible.
4. **Bounded everything.** Queues, buffers, waits, retries, searches and shutdown all have limits.
5. **Measure, don't guess.** Each counter means exactly one thing; unavailable metrics are labelled.

## 2. Module map

```
 apps/demo (log processing)          apps/bench (benchmark CLI)
            \                              /
             +------------ runtime -------+        <- public facade: Session, Sender, Receiver
                     |            |
              optimize        migration            <- policies + migration engine
             /   |   \          |
        predict  |  batching  transport  io  process
             \   |   /     \      |      /     /
              telemetry    memory  protocol     <- shared building blocks
                     \       |      /
                          core                     <- RAII, clock, errors, CLI, JSON, logging
```

| Module | Headers (under `include/kernivex/`) | Responsibility | Depends on |
|---|---|---|---|
| core | `core/handle.hpp`, `core/clock.hpp`, `core/error.hpp`, `core/cli.hpp`, `core/json_writer.hpp`, `core/log.hpp` | RAII wrappers (`UniqueHandle`, `UniqueSocket`, `MappedView`), QPC clock, error type with Win32 code, CLI parser that rejects unknown options, minimal JSON writer, stderr logging | Windows SDK only |
| protocol | `protocol/frame.hpp`, `protocol/crc32.hpp`, `protocol/frame_parser.hpp` | 40-byte header encode/decode, CRC-32, incremental parser for partial reads | core |
| memory | `memory/buffer_pool.hpp`, `memory/bounded_queue.hpp`, `memory/budget.hpp` | Fixed-size buffer pool, bounded MPSC/SPSC queues with blocking timeouts, application buffer budget accounting | core |
| telemetry | `telemetry/counters.hpp`, `telemetry/histogram.hpp`, `telemetry/process_stats.hpp`, `telemetry/capabilities.hpp` | Counters, log-bucket latency histogram, CPU/memory/handle stats, capability probe (Windows build, I/O ring, ETW access, high-resolution timer) | core |
| process | `process/session.hpp`, `process/child_process.hpp`, `process/control_channel.hpp` | Session ID and token, secure object names and DACL, spawning the child, control-channel messages | core, protocol |
| transport | `transport/transport.hpp`, `transport/pipe_transport.hpp`, `transport/socket_transport.hpp`, `transport/shm_transport.hpp`, `transport/shm_ring.hpp` | Common `ITransport` interface + three implementations | core, protocol, memory, telemetry, io |
| io | `io/iocp.hpp`, `io/overlapped_op.hpp`, `io/file_reader.hpp`, `io/ioring_reader.hpp` | IOCP wrapper, owned OVERLAPPED operations, file reads with adaptive depth, I/O ring read-batching backend with fallback (M10B, §13) | core, memory, telemetry |
| batching | `batching/batcher.hpp`, `batching/policy.hpp`, `batching/drab.hpp` | Batch accumulation and flush triggers; fixed, queue-adaptive and DRAB policies | core, memory, telemetry |
| migration | `migration/engine.hpp`, `migration/policy.hpp`, `migration/camo.hpp` | Migration state machine (migration_protocol.md); threshold and CAMO decision policies | core, process, transport |
| predict | `predict/features.hpp`, `predict/forecaster.hpp`, `predict/uncertainty.hpp` | Per-interval features, Holt forecaster, residual-quantile intervals, shift detector | core, telemetry |
| optimize | `optimize/config.hpp`, `optimize/calibration.hpp`, `optimize/cost_model.hpp`, `optimize/jaco.hpp`, `optimize/independent.hpp` | Configuration space, calibration table, cost model, JACO variants, independent policy bundle | predict, batching, migration |
| runtime | `runtime/runtime.hpp` | Facade wiring everything together for applications | all of the above |
| workload | `workload/generator.hpp` (internal to apps) | Deterministic workloads and replay | core |

## 3. Transports

All transports implement the same interface (sketch):

```cpp
// include/kernivex/transport/transport.hpp  (original sketch; the implemented interface is in the header)
enum class TransportKind { Pipe, Socket, Shm };
class ITransport {
public:
    virtual ~ITransport() = default;
    virtual TransportKind kind() const noexcept = 0;
    // Sends whole frames from 'batch' in order. Returns after all bytes are
    // accepted by the transport, or an error/timeout. Never reorders.
    virtual Result<void> send_batch(std::span<const FrameView> batch, Deadline d) = 0;
    // Receives bytes into the parser until at least one complete frame or timeout.
    virtual Result<std::size_t> receive(FrameSink& sink, Deadline d) = 0;
    virtual Result<void> shutdown_send(Deadline d) = 0;   // orderly end of stream
    virtual void close() noexcept = 0;                    // idempotent
};
```

### 3.1 Named pipe (`pipe`)

- Name: `\\.\pipe\kernivex-<session-id>-data-<epoch>`; byte mode; created by the producer with `CreateNamedPipeW`, `PIPE_REJECT_REMOTE_CLIENTS`, `FILE_FLAG_FIRST_PIPE_INSTANCE`, max instances 1, a current-user-only security descriptor.
- `sync` mode: blocking `WriteFile`/`ReadFile` with bounded waits implemented through OVERLAPPED + `WaitForSingleObject` timeout (so a stuck peer cannot hang us). `iocp` mode: OVERLAPPED completions through the process's IOCP.
- A batch is written as one contiguous buffer when it fits (one submission); partial writes continue from the exact byte offset.

### 3.2 Loopback TCP (`socket`)

- Winsock2 (`WSAStartup` 2.2). The producer binds `127.0.0.1:0`, reads the assigned port with `getsockname`, sends `{port, token}` to the consumer over the validated control channel, accepts exactly one connection, then closes the listener.
- The first frame on the socket is an AUTH frame carrying the 128-bit session token; a wrong token closes the connection and aborts.
- `TCP_NODELAY` is set so that **KERNIVEX, not Nagle's algorithm**, decides batching (otherwise two batching mechanisms would interfere and the experiment would be unfair).

### 3.3 Shared memory (`shm`)

Mapping name `Local\kernivex-<session-id>-shm-<epoch>`, created with `CreateFileMappingW` (page-file backed, current-user-only DACL), mapped in both processes with `MapViewOfFile`.

**Layout (all offsets from the start of the mapping, all integers little-endian):**

| Offset | Size | Field | Written by |
|---|---|---|---|
| 0 | 4 | magic `"KXSH"` | producer (at creation) |
| 4 | 2 | layout version | producer |
| 6 | 2 | reserved | — |
| 8 | 16 | session id | producer |
| 24 | 4 | slot count N (power of two) | producer |
| 28 | 4 | slot size (bytes, ≥ 16 384) | producer |
| 32 | 32 | reserved | — |
| 64 | 8 | `tail` — total slots published (64-byte aligned, own cache line) | producer only |
| 128 | 8 | `head` — total slots consumed (own cache line) | consumer only |
| 192 | 4 | `consumer_sleeping` flag (own cache line) | consumer sets, producer reads |
| 256 | 4 | `producer_sleeping` flag (own cache line) | producer sets, consumer reads |
| 320 | 4 | `closed` flag | either side |
| 4096 | N × slot size | slots: each holds one frame (header + payload) | producer writes, consumer reads |

**Invariants (SHM-I1..I6):**

- **SHM-I1** `0 ≤ tail − head ≤ N` at every instant.
- **SHM-I2** Only the producer writes `tail` and slot contents; only the consumer writes `head`.
- **SHM-I3** A slot's bytes are completely written **before** `tail` is advanced (publish with a full-barrier `InterlockedExchange64`); the consumer reads `tail` with a full-barrier Interlocked read **before** reading slot bytes.
- **SHM-I4** The shared region contains no pointers — only integers and offsets.
- **SHM-I5** The consumer validates magic, version, session id, N and slot size before use, and validates every frame header like any other transport.
- **SHM-I6** Counters are 64-bit and never wrap in practice (2^64 slots).

**No-missed-wakeup protocol (consumer side, `sleep-flag` strategy):**

```
loop:
  if head != Interlocked-read(tail): consume; continue
  InterlockedExchange(consumer_sleeping, 1)        // full barrier
  if head != Interlocked-read(tail):               // re-check after announcing sleep
      InterlockedExchange(consumer_sleeping, 0); continue
  WaitForSingleObject(data_event, bounded_timeout) // auto-reset event
  InterlockedExchange(consumer_sleeping, 0)
```

Producer after publishing: `if InterlockedCompareExchange(consumer_sleeping, 0, 0) == 1 then SetEvent(data_event)`. Because both sides use full barriers, either the consumer's re-check sees the new `tail`, or the producer sees the sleeping flag and signals — never neither. The bounded wait timeout is a second safety net and is counted (a timeout that finds data is logged as a "late wake-up" bug indicator). The same protocol runs in reverse with `space_event` when the ring is full.

**Notification strategies (`n`):** `per-message` (signal after every slot), `per-batch` (signal once per batch), `sleep-flag` (signal only when the consumer announced sleep), `grouped` (sleep-flag plus at most one signal per k slots or per timer tick). Every `SetEvent` call is counted as a notification.

## 4. Frame format (all transports)

| Offset | Size | Field | Notes |
|---|---|---|---|
| 0 | 4 | magic | `0x58564E4B` (stored little-endian, so the bytes read `K N V X`) |
| 4 | 1 | version | 1 |
| 5 | 1 | header length | 40 |
| 6 | 2 | type | DATA, AUTH, DRAIN_MARK, END_OF_STREAM |
| 8 | 2 | flags | reserved bits must be 0 |
| 10 | 2 | reserved | must be 0 |
| 12 | 4 | epoch | migration epoch |
| 16 | 8 | sequence | data messages: 1, 2, 3 and so on, continuous across epochs |
| 24 | 8 | enqueue QPC | producer timestamp when the app enqueued the message |
| 32 | 4 | payload length | 0 – 16 344 |
| 36 | 4 | payload CRC-32 | IEEE CRC-32 of the payload bytes |

Control-channel messages reuse the same header with control types (HELLO, HELLO_ACK, FEEDBACK, MIGRATE_PROPOSE, MIGRATE_PREPARED, MIGRATE_NACK, DRAINED, COMMIT, COMMIT_ACK, ABORT, ABORT_ACK, SHUTDOWN, SHUTDOWN_ACK, ERROR). Validation order on receipt: magic → version → header length → type known for this channel → reserved fields zero → payload length ≤ limit → CRC → sequence/epoch rules.

## 5. State machines and invariants

### 5.1 Session lifecycle (both processes)

```
INIT --spawn ok--> SPAWNED --control connected + PID ok--> HANDSHAKE
HANDSHAKE --HELLO/HELLO_ACK ok--> READY --data channel up--> RUNNING
RUNNING --all messages sent / SHUTDOWN--> DRAINING --END_OF_STREAM + SHUTDOWN_ACK--> CLOSED
any state --error or timeout--> ABORTING --bounded cleanup--> CLOSED
```

| ID | Invariant |
|---|---|
| SES-I1 | No application data is sent before READY. |
| SES-I2 | Every state except CLOSED has a timeout; timeout moves to ABORTING. |
| SES-I3 | ABORTING always reaches CLOSED within a bounded time (cancel I/O, wait bounded for completions, close handles, terminate *only* our own child if it has not exited). |
| SES-I4 | Exactly one consumer process per session; a second connection attempt is rejected. |

### 5.2 Batcher (sender side)

```
IDLE --message enqueued--> ACCUMULATING
ACCUMULATING --flush trigger--> FLUSHING --submitted--> IDLE or ACCUMULATING
FLUSHING --transport error--> FAILED
any --drain request--> FLUSHING (forced) --> DRAINED
```

| ID | Invariant |
|---|---|
| BAT-I1 | Messages leave the batcher in exactly the order they entered. |
| BAT-I2 | The oldest queued message never waits longer than w plus one control-loop latency (measured; bounded by timer resolution). |
| BAT-I3 | A batch never exceeds b messages or the batch byte cap. |
| BAT-I4 | Policy changes (b, w) take effect only between batches. |

### 5.3 OVERLAPPED operation lifecycle (`iocp` mode)

```
FREE --prepare(buffer)--> PREPARED --ReadFile/WriteFile/WSASend issued--> SUBMITTED
SUBMITTED --completion packet dequeued--> COMPLETED --result processed--> RETIRED --> FREE
SUBMITTED --CancelIoEx--> CANCEL_REQUESTED --completion packet (ERROR_OPERATION_ABORTED or success)--> COMPLETED
PREPARED --issue failed synchronously--> RETIRED
```

| ID | Invariant |
|---|---|
| IO-I1 | The buffer and OVERLAPPED of an operation are not touched, freed or reused between SUBMITTED and RETIRED. |
| IO-I2 | Every SUBMITTED operation eventually produces exactly one completion, including after cancellation; shutdown waits (bounded) for all of them. |
| IO-I3 | Per ordered byte stream, at most one send is SUBMITTED at a time. |
| IO-I4 | The number of SUBMITTED independent operations never exceeds the current depth d. |
| IO-I5 | Handles are associated with the IOCP once; the completion key identifies the owning object. |

If `FILE_SKIP_COMPLETION_PORT_ON_SUCCESS` is used later, the synchronous-success path must be handled explicitly; initially it is **not** used (simpler, fewer edge cases).

### 5.4 Controller / configuration state machine

```
SAFE_DEFAULT --warm-up done (≥ K intervals of observations)--> ACTIVE
ACTIVE --better x found, passes hysteresis--> RECONFIGURING
RECONFIGURING --non-transport change applied between batches--> ACTIVE
RECONFIGURING --transport change, CAMO approves--> MIGRATING (migration_protocol.md) --> ACTIVE
MIGRATING --rollback--> ACTIVE (old transport, cooldown)
any --model invalid / repeated errors / calibration missing--> FALLBACK (safe default config) --cooldown--> ACTIVE
```

Safe default: `pipe` (or the starting transport), b = 1, w = 0, d = 1, n = `sleep-flag`.

| ID | Invariant |
|---|---|
| CTL-I1 | The controller reads only observations up to the current interval (causality). |
| CTL-I2 | At most one reconfiguration is in progress at a time. |
| CTL-I3 | Every chosen configuration is feasible (budget, transport constraints, deadline constraints). |
| CTL-I4 | Controller CPU time per decision is measured; the search space is bounded (algorithms.md §5.5). |

## 6. Memory, queues and backpressure

- **Buffer pool:** fixed-size buffers (16 KiB frame + batch buffers) allocated once at start-up from the budget; acquire/release are O(1); exhausting the pool causes backpressure, not allocation.
- **Bounded queues:** application → sender queue (capacity in messages, default 4096), receiver → application queue (default 4096). Full queue = producer blocks with timeout or gets `WouldBlock`.
- **Budget accounting:** `app_buffer_bytes` counts only KERNIVEX-owned buffers (pool + rings mapped by this process). Private bytes and working set (from `GetProcessMemoryInfo`) and handle count (`GetProcessHandleCount`) are reported separately — they measure different things.

## 7. Instrumentation

| Counter | Exactly what it counts |
|---|---|
| `logical_messages` | Application messages delivered |
| `win32_calls` | Calls made through KERNIVEX's own Win32 wrappers (by API name) |
| `submissions` | Data-moving operations issued (WriteFile/WSASend/ReadFile/WSARecv or ring publish) |
| `completions` | Completions retired (IOCP packets or synchronous completions) |
| `notifications` | SetEvent / ReleaseSemaphore calls |
| `wakeups` | Returns from waits that found work |
| `nt_syscalls`, `context_switches` | Only from ETW with attribution and lost-event counts; else `"unavailable"` |

Latency: per message, `deliver_qpc − enqueue_qpc`, converted with `QueryPerformanceFrequency`; recorded in a log-bucket histogram with bounded memory (relative error ≤ 1%, design target).

## 8. Log-processing demo (`apps/demo`)

Producer: reads a log file in chunks (file-read stage uses adaptive depth d with OVERLAPPED reads at distinct offsets — these are independent operations, so d > 1 is safe) or generates synthetic web-server-style lines from a seed; splits into lines; sends each line (or line group) as a message. Consumer: parses severity, status code and latency fields; aggregates counts; computes a running checksum over (sequence, payload CRC) pairs. Producer computes the same checksum over what it sent; equality proves completeness and order.

## 9. Dashboard (`dashboard/`)

`dashboard/app.py` (Flask) binds to `127.0.0.1` only. It serves the curated results in `results/curated/` (including the nested Stage D2 layout `D2-<stamp>/<profile>`), the log-processing comparison `RQ5-demo/summary.json`, and a sanitized platform summary (no process ids or machine names), all read-only. `dashboard/runner.py` can start one whitelisted benchmark or demo run at a time. The page is plain JavaScript (`kx.js`, `charts.js`, `views_results.js`, `views_live.js`, `boot.js`) with no external libraries, and presents eight views that follow proposal section 6.10: overview of the research questions, run an experiment, policy comparison, paired tests, resources and communication, optimization decisions, the log-processing application, and platform and evidence.

## 10. Security model

| Threat (local, same machine) | Control |
|---|---|
| Another process squats the pipe name | `FILE_FLAG_FIRST_PIPE_INSTANCE` + random 128-bit session id in the name |
| Another process connects to the pipe | Current-user DACL; `PIPE_REJECT_REMOTE_CLIENTS`; producer checks client PID equals the spawned child |
| Another process connects to the TCP port | Bind 127.0.0.1 only; single accept; token authentication; listener closed after accept |
| Another process opens the mapping/events | Current-user DACL; random names; header validation |
| Malformed or malicious frames | Strict header validation, length limits, CRC, sequence/epoch checks |
| Resource exhaustion | Bounded queues, pool, timeouts |

Session id and token come from `BCryptGenRandom`. The token is sent only over the PID-validated control pipe, never on a command line. Nothing requires or requests elevation.

## 11. Threads (initial design)

| Process | Thread | Role |
|---|---|---|
| Producer | app thread | Generates/reads messages, enqueues |
| Producer | sender thread | Batcher + transport sends; runs the controller every control interval (default 50 ms) |
| Producer | control thread | Control channel I/O (feedback, migration messages) |
| Consumer | receiver thread | Transport receive, validation, delivery to app queue |
| Consumer | app thread | Processes messages |
| Consumer | control thread | Control channel I/O |
| Either (iocp mode) | one IOCP worker | Dequeues completions with `GetQueuedCompletionStatusEx` |

## 12. Build layout

Root `CMakeLists.txt`, Ninja, single-config Release. `CMAKE_RUNTIME_OUTPUT_DIRECTORY` = `${CMAKE_BINARY_DIR}` so executables land exactly at `build\kernivex_demo.exe` and `build\kernivex_bench.exe`. Library target `kernivex` (static). Test executable `build\kernivex_tests.exe` registered with CTest using labels `unit`, `capability`, `optional`, `cli`, `standalone` (later milestones add `integration`, `migration`, `slow`).

Compiler flags: `/std:c++20 /W4 /permissive- /EHsc /utf-8 /Zc:__cplusplus /sdl`. Definitions: `UNICODE`, `_UNICODE`, `WIN32_LEAN_AND_MEAN`, `NOMINMAX`, `_WIN32_WINNT=0x0A00`, **`NTDDI_VERSION=0x0A00000C`**. The NTDDI value is a verified correction: with `0x0A00000B`, Windows SDK 10.0.26100.0's `ioringapi.h` failed to compile under MSVC 19.52 (environment_report.md §2.2).

The configuration stops with an explanation unless it is Windows + MSVC + Ninja + x64 (two CMake checks), and `include/kernivex/core/platform.hpp` repeats the x64 check at compile time.

**Standalone probe.** `probes/` is an independent CMake project (`cmake -S probes -B build-probe ...`) with one source file and no dependency on the library. It was verified on the author's laptop on 16 Dec 2026. The root build also includes it (`KERNIVEX_WITH_STANDALONE_PROBE`, default ON), producing `build\capability_probe.exe` and the CTest test `standalone_capability_probe`. The library's own probes (`include/kernivex/telemetry/capabilities.hpp`, used by `kernivex_bench --probe-capabilities`) produce the JSON report that later milestones consume.

## 13. I/O ring file-read backend (milestone M10B, implemented)

The file-read stage (log reader in the demo) gets two interchangeable backends behind one interface:

| Backend | When used | Batching |
|---|---|---|
| `overlapped_iocp` | always available (verified) | up to d independent OVERLAPPED reads in flight, completions through the IOCP |
| `ioring` | only if the start-up probe reports ring creation and `IORING_OP_READ` support | k reads queued, then **one** `SubmitIoRing` call; completions popped with `PopIoRingCompletion` |

Rules: the probe runs at every start (results may differ between runs); the ring functions are resolved with `GetProcAddress`, never imported; only READ (and, if used, file/buffer registration and CANCEL, all reported supported) is used — write and flush are untested and excluded; a buffer is reused only after its completion has been popped (the ring equivalent of IO-I1); any ring failure switches the stage to `overlapped_iocp` and is reported. No claim of kernel system-call reduction is made unless ETW measurements (M19) show it.


## Appendix — M04 concrete control-plane contract

The M03 header (40 bytes, v1, CRC-32, little endian) and assigned type IDs are unchanged. M04 uses these payloads and separate control sequences; they are implementation decisions for the previously unspecified control-message payloads:

| Message | Payload bytes | Meaning |
|---|---:|---|
| HELLO | 32 | session id (16) then token (16), sent by producer only after validating child PID |
| HELLO_ACK | 32 | exact echo of id and token from consumer |
| SHUTDOWN | 16 | session id |
| SHUTDOWN_ACK | 16 | session id |

Each direction starts at sequence 1; no gaps/reuse; epoch 1 during M04; enqueue QPC field 0 for these control frames. Consumer validates header version and session ID; producer checks ACK ID and token. The pipe is `\\.\pipe\kernivex-<32 lowercase hex digits>-control`. One control owner/thread and one budgeted frame slot per endpoint, no data transport or IOCP association. A received view is borrowed until the next channel operation. READY -> DRAINING is permitted only for zero-data control-only shutdown. M05+ must provide data-plane drain before shutdown and M13 must use the current committed epoch. The runtime calls the control channel only with bounded deadlines. Cancellation drains the submitted operation before return; exceptional inability to retire ends the process without unwinding the active buffer; a private kill-on-close job protects its child. The job must accept assignment; otherwise startup fails with the captured Windows error. See development status §14 for limitations.


## Appendix — M05–M07 initial data-plane setup

The original 40-byte frame header and all existing type values are retained. Initial endpoint setup adds two explicit v1 control-channel values, `DATA_OFFER = 0x010E`, `DATA_READY = 0x010F` (following `ERROR = 0x010D`). Both carry the same 12-byte little-endian endpoint payload: byte 0 offer version 1, byte 1 kind (1 pipe, 2 TCP, 3 SHM), bytes 2–3 reserved zero, bytes 4–5 TCP port (otherwise zero), bytes 6–7 reserved zero, bytes 8–11 SHM slot count (otherwise zero). Slot size is fixed at 16,384; SHM names include session ID and epoch, event suffixes `-data` / `-space`. The producer creates the endpoint before sending DATA_OFFER. Consumer connects then echoes the offer in DATA_READY. Producer accepts and validates PID (pipe) or AUTH (socket) before accepting readiness; SHM relies on the authenticated control channel and validated mapping. No application data before READY/endpoint setup. The TCP token is already received over HELLO; it is not exposed via argv or repeated in the offer. TCP AUTH frame has sequence 0, QPC 0, the offered epoch and 16-byte token.

`ITransport` uses one-frame borrowed receives rather than the original sketch's sink callback. Sender batches at most 128 FrameViews, encoded into one budgeted contiguous slot; the transport performs exact byte transfer or individual ring publication. The common data-plane interface has no policy logic. For M05–M07, `runtime::begin_data`, `finish_data`, `consume_session` implement initial epoch 1 and EOS. EOS sequence equals last delivered DATA sequence (zero if none), empty payload. Final FEEDBACK has a 16-byte payload: count u64 and FNV-1a checksum u64 of little-endian (sequence u64, payload CRC u32) pairs. Producer compares both, then closes data endpoint and performs existing SHUTDOWN/ACK. Migration and periodic feedback use later defined contracts. M04 control-only SHUTDOWN remains legal.

M07 initially implements only sleep-flag notifications; M09 implements the other notification strategies. Ring uses nonnegative signed 64-bit indices to match Interlocked APIs, stops before signed overflow; one fixed slot per frame, no pointer fields. All mapping views charged to the local Budget. Endpoint transfer is single-owner, terminal on I/O failure. Current native tests pending; see development_status.md §15.


## Appendix — M08–M09 measured benchmark protocol and policies

The legacy M07 12-byte offer and 16-byte digest are unchanged. For a measured session `DATA_OFFER` and `DATA_READY` carry 52 bytes: legacy offer plus five little-endian u64 words (measurement version 1, expected messages, deadline in us, consumer service delay in us, run timeout in seconds). Consumer validates ranges before opening the transport and echoes the exact offer. Producer owns the overall deadline; consumer gets a bounded timeout allowance from offer arrival. DATA timestamp is enqueue attempt QPC, after offered pacing and before buffer/queue admission. Final measured FEEDBACK is 232 bytes, 29 little-endian u64 words: version=1, count, checksum, payload bytes, miss count; histogram count/P50/P95/P99/max (ns); consumer CPU 100ns delta, sampled private peak, OS working-set peak, sampled handle peak, budget peak; transport stats in the declaration order of the explicit counter field table in `runtime/measurement.cpp`. Parent checks count/bytes/digest and report invariants, then shuts down. ERROR is a one-byte KERNIVEX exit code 1, 3 or 4 (best effort; no token/error detail in payload). Legacy mode is still supported. No periodic FEEDBACK yet, so later control loop work must extend the protocol rather than treating the final aggregate as an interval observation.

One paced application producer thread, 512 x 16 KiB reusable frame slots and 256 FIFO descriptors, one sender/control owner. Batches have up to 128 frames but no more than 64 KiB encoded bytes. One pending frame is retained if it cannot fit. Static sends one, fixed uses b/w, queue-adaptive drains current ready leases up to caps; max-wait 0 means no intentional wait. The queue is closed and producer joined on teardown. Receiver delivers each validated frame directly (no extra receiver-side queue yet). Short pacing uses QPC yield/recheck and longer delays Sleep(1); not a real-time timer. Notification grouping flushes at group size (8), batch end and full-ring boundary, with receiver space signaling unchanged; no periodic independent timer yet. See development_status §16 for exact measurement scope. JACO/DRAB interval observation, full deadline guard and async IOCP are not implemented in this milestone.


## Appendix — M10/M10B execution extension

The measured DATA_OFFER/DATA_READY extension is now 60 bytes, version 2, adding a final little-endian u64 `exec` (0 sync, 1 IOCP); decode of the previous 52-byte v1 and original 12-byte offer is retained. Final measured feedback remains 232 bytes. Both data endpoints enable IOCP after authenticated setup; no port association for the control channel. `ITransport::enable_iocp` applies to pipe/TCP only. Stream transfer uses one outstanding operation; file groups use up to 16 independent reads, sorted offsets and disjoint buffers. Production dispatcher is single-owner and uses a fixed table, not the M02 concurrent registry. After all packets/CQEs retire, file reader exposes contiguous bytes in offset order, one bounded view per group. See development status §17 for failure/fallback and adaptive-depth decisions, M11 integration and native verification gate.


## M11/M12 implementation notes (Windows verification pending)

The benchmark and demo now share the producer worker, bounded admission, sender batch builder and consumer process. The demo worker reads file groups with M10B FileReader (or generates records), preserves exact LF/CRLF and final unterminated record, and emits one record per DATA frame. Separate consumer-side and producer-side summaries use bounded fixed counters, with final digest and summary equality required. File byte totals are compared against delivered bytes. Measurement offer v3 uses existing 60-byte layout with flag bits (0 IOCP, 1 log, 2 file-variable count, 3 interval feedback); v1/v2 remain accepted. A negotiated SAMPLE_MARK=0x10 on DATA channel is distinct from DRAIN_MARK, same epoch and last DATA seq, empty payload and zero enqueue timestamp. FEEDBACK of 32 bytes carries u64 little-endian version=1, total, interval count and p99_ns. Sender blocks until validated feedback; only then changes b/w between batches. A separate final log FEEDBACK follows the existing measured final report (version=1, five u64 totals, five severity counts, 501 status counts, total 4096 bytes). No control channel ownership changes. All real source bytes and file read buffer reservations bounded; summaries are fixed metadata. Synchronous feedback barrier overhead recorded explicitly; full asynchronous feedback and migration still pending.


### M13 runtime integration (native gate pending)

`runtime/migration.hpp/.cpp` implements transactional producer/consumer
migration using current session epoch, existing data endpoint factories
and the authenticated control pipe. A sender-side migration rendezvous
between completed batches permits a synchronized control handshake without
a second thread owning either endpoint. The bounded application queue
continues accepting until full; queued frame headers are assigned the
committed epoch at dispatch. The consumer retains DataOrder, Digest,
histograms and log summaries. EpochCounters sums selected data-path
counter deltas across retired transports. Threshold policy in
`optimization/threshold.hpp/.cpp` observes only completed offered-rate
windows, not future scheduled arrivals. See migration_protocol.md §10 for
protocol changes relative to the original draft.


### M14 CAMO layer (native gate pending)

`optimization/camo.hpp/.cpp` consumes a closed observation's rate lower proxy
and transport-specific candidate cost estimates; it owns pair-specific cost
EWMA, candidate hysteresis, one pending approval and bounded cooldown. It
does not own endpoints or call Win32. The sender maps an approval into the
existing M13 migration transaction, measures wall pause and actual producer/
child CPU counters, estimates affected messages, then reports a confirmed
outcome to CAMO. A failed/ambiguous session stops through M13; only a proven
rollback records a clean rollback outcome. Provisional cost scores are
replaceable by M15 calibration and forecasting, without changing the gate.

## 17. Implemented design: differences and additions

Verified on the author's laptop unless stated. Evidence: `docs/development_status.md`.

| Topic | Original sketch | Implemented |
|---|---|---|
| Runtime queue and pool | 4096 descriptors | 256 descriptors and 512 fixed 16 KiB slots (8 MiB) so the whole process, including transport buffers, fits the 32 MiB budget (M08) |
| Message types | names only | numeric IDs assigned in M03: DATA to END_OF_STREAM 1 to 4, control 0x0100 to 0x010D; DATA_OFFER, DATA_READY (M05 to M07), SAMPLE_MARK 0x10 (M12), MIGRATION_MARK and DRAIN_MARK (M13) |
| Integrity check | per message CRC | per frame CRC-32, sequence order, and a rolling FNV-1a digest of (sequence, payload CRC) pairs compared by both processes at the end |
| Socket send path | one `send` per frame | since Stage A a batch is sent with one multi-buffer `WSASend` (gather); partial sends advance a cursor in both the synchronous and IOCP paths |
| Frame header encoding | via full frame | `protocol::encode_header` encodes the 40-byte header alone so a batch can be gathered without copying payloads |
| IOCP completion retrieval | `GetQueuedCompletionStatus` | single request: `GetQueuedCompletionStatus`; file groups of several requests: `GetQueuedCompletionStatusEx`, which returns many completions per call (Stage A) |
| Migration | sketch | synchronous protocol with MIGRATION_MARK rendezvous, DRAIN_MARK, COMMIT/ACK, rollback with ABORT_ACK, exit code 6 on ambiguous commit (`docs/migration_protocol.md`) |
| Policies | DRAB, CAMO, JACO, JACO-X | ten `--mode` values; `independent`, `jaco`, `predictive`, `jaco-x` need the measured calibration table |
| Ablations | A1 to A7 | switches `--ablation none|no-depth|no-notify|no-uncertainty|no-prediction|no-migration|no-hysteresis` and `--weight` (Stage B added A1, A5, A6) |
| Contention (proposal section 16) | not designed | `kernivex_load.exe` runs CPU or memory load in a **separate process** inside a Job object (kill on close, own time limit). Separate so that it does not disturb the producer's CPU measurements or CAMO's CPU-cost estimates. CPU load uses half of the logical processors; memory load uses at most 4 threads of 32 MiB (128 MiB total). Selected with `--contention none|cpu|memory` (Stage B) |
| Dashboard | read-only | still bound to 127.0.0.1; Stage C2 added `dashboard/runner.py`: whitelisted options, one native run at a time, 300 s limit, cancel, no shell, host-name and custom-header checks |
| Experiment tools | M18 profiles | profiles smoke, standard, full, ablation, contention; `scripts/run_demo_comparison.py` for the application comparison (RQ5); `scripts/plot_results.py` for figures |
| ETW counters | optional | blocked: kernel tracing needs administrator rights (Win32 error 5 at `StartTrace`); the runtime reports Win32 wrapper-call counts and labels system calls and context switches "unavailable" |

