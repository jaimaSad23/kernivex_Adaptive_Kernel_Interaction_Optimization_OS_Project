# KERNIVEX — Adaptive I/O Batching and Dynamic IPC Optimization Runtime for Windows

**Developed by: Jaima Islam Sadia**
**Student ID: 2322124042**
**Course: CSE323 — Operating Systems Design**
**Department: Electrical and Computer Engineering**
**Platform: Native Windows 10/11 x64 (C++20, Win32) with a local web dashboard**

KERNIVEX is a native Windows runtime that moves messages between two cooperating processes and keeps choosing the cheapest way to do it while the workload changes. It combines three interprocess transports (named pipes, loopback sockets and shared memory), adaptive I/O batching, live transport migration, I/O Completion Ports, short-term workload prediction and an uncertainty-aware joint optimizer called JACO-X. Every claim is backed by a reproducible benchmark, and every run is checked for message loss, duplication, reordering and corruption before it is accepted.

## Project Video Demo
## Project Video Demo
<table>
  <tr>
    <td align="center">
      <a href="https://youtu.be/05lmJTao0w4?si=5Z0mO9evhgAvkmfE">
        <img src="./KERNIVEX_Title_Slide.png"
             alt="KERNIVEX project demo"
             width="640">
        <br>
        <strong>▶ Watch the KERNIVEX demo</strong>
      </a>
    </td>
  </tr>
</table>

## Table of Contents

- [Research Questions](#research-questions)
- [Features](#features)
- [Technology Stack](#technology-stack)
- [System Architecture](#system-architecture)
- [Project Structure](#project-structure)
- [Installation and Setup](#installation-and-setup)
- [Build and Test](#build-and-test)
- [Running the Programs](#running-the-programs)
- [Dashboard](#dashboard)
- [Reproducing the Experiments](#reproducing-the-experiments)
- [Results](#results)
- [Operating System Concepts Covered](#operating-system-concepts-covered)
- [Tests](#tests)
- [Troubleshooting](#troubleshooting)
- [Security and Current Limitations](#security-and-current-limitations)

## Research Questions

| ID | Question |
| --- | --- |
| RQ1 | Can adaptive I/O batching reduce submission overhead while keeping latency acceptable? |
| RQ2 | Can workload-aware IPC migration beat a fixed IPC mechanism? |
| RQ3 | Can jointly optimizing transport, batching, dispatch timing and queue depth beat optimizing each one independently? |
| RQ4 | Can prediction and uncertainty estimation reduce unnecessary reconfiguration and improve stability? |
| RQ5 | Does the framework give a measurable benefit in a practical application on resource-constrained Windows hardware? |

The main hypothesis is that joint optimization can outperform independently tuned strategies under changing workloads. The project reports what was measured, including the cases where the hypothesis was not supported (see [Results](#results)).

## Features

### Communication runtime

| Feature | Description |
| --- | --- |
| Three transports | Named pipes, local Winsock (loopback TCP) and shared memory, all behind one unified interface. Applications never touch transport-specific code. |
| Process management | Creates, monitors and shuts down the producer and consumer processes with `CreateProcessW`, with controlled cleanup of every handle. |
| Message framing | A 40-byte frame header with a CRC-32 checksum and sequence numbers. The receiver verifies integrity, order and completeness. |
| Bounded resources | Memory budget, bounded queues, reusable buffer pool and backpressure, so a fast producer cannot overwhelm a slow consumer. |
| Asynchronous I/O | Windows OVERLAPPED I/O with I/O Completion Ports and batched completion retrieval (`GetQueuedCompletionStatusEx`). Windows I/O Ring file reads are used where the OS supports them. |
| Notification strategies | Individual and grouped wake-ups using events, so the synchronization overhead can be reduced and measured. |

### Optimization policies

| Policy mode | What it does |
| --- | --- |
| `static` | One message per send. The conventional baseline. |
| `fixed` | Fixed-size batching. With a calibration table it becomes the best fixed configuration found on calibration workloads. |
| `queue-adaptive` | Batch size follows queue length. |
| `drab` | **DRAB**, Deadline and Resource-Aware Adaptive Batching. Adapts batch size and wait time using deadlines, operation cost and buffer capacity. |
| `threshold-migration` | Moves between transports when a simple threshold is crossed. |
| `camo` | **CAMO**, Cost-Aware Migration Optimization. Migrates only when the expected cumulative benefit exceeds the migration cost plus a stability margin, with minimum residency, hysteresis and cooldown. |
| `independent` | Batching and migration optimized separately. |
| `jaco` | Reactive joint optimization. |
| `predictive` | Predictive joint optimization using a short-term forecast. |
| `jaco-x` | **JACO-X**, the full system: prediction, uncertainty, empirical models and bounded configuration search over transport, batch size, wait time, queue depth and notification strategy. |

JACO-X scores each candidate configuration `x = (m, b, t, q, w)` with the proposal's objective
`J(x) = αL̂₉₉ + βŜ + γĈ + δM̂ + λD̂ + μK + ρU`, rejects infeasible candidates, and keeps the current validated configuration when the predicted gain is not reliable enough.

### Live IPC migration

The migration controller is an explicit state machine with a persistent, independent control channel:

1. Select a candidate transport.
2. Verify the replacement transport is available.
3. Establish a migration epoch.
4. Fix the final sequence number of the old transport.
5. Flush pending transmissions.
6. Obtain the receiver's acknowledgment of the switching boundary.
7. Commit the new configuration.
8. Resume communication.
9. Validate ordering and integrity.

Timeouts are bounded and the protocol rolls back safely before the commit stage. If the outcome cannot be determined safely, the session reports an error (exit code 6) instead of silently duplicating or corrupting data. All six directed transitions (pipe, socket and shared memory in every direction) are tested, together with repeated migration stress tests.

### Measurement and evidence

| Feature | Description |
| --- | --- |
| Benchmark runner | `kernivex_bench` runs 6 workloads (steady, bursty, mixed, alternating, deadline, slow-consumer) and prints JSON. |
| Metrics | Throughput, mean latency, P95 and P99 latency, total time, submissions and notifications per message, Win32 call counts, CPU time, memory, deadline misses, migration overhead, decision overhead, prediction error and the four integrity counters. |
| Ablation | `jaco-x` with one component removed at a time: no prediction, no uncertainty, no hysteresis, no migration, no grouped notification. |
| Contention | Controlled CPU and memory load while a benchmark runs. |
| Statistics | Calibration seeds are kept separate from held-out evaluation seeds. Policies are compared with paired bootstrap confidence intervals on P99 latency. |
| Practical application | A multi-process log-processing pipeline (ingest, parse, classify, filter, aggregate, report) that runs over any transport and policy. |
| Capability probe | Reports which Windows features this machine supports (for example I/O Ring) before relying on them. |

### Dashboard

| Section | Description |
| --- | --- |
| Overview | A ledger answering RQ1 to RQ5 from the loaded result set, with a better / worse / inconclusive verdict for each comparison. |
| Policies | Compare every policy by workload and message size. |
| Paired P99 | Forest plot of the paired P99 differences with 95% confidence intervals. |
| Resources | CPU time, memory, submissions and notifications per message. |
| Decisions | Optimizer decisions, controller overhead, ablation and contention results. |
| Run lab | Start one whitelisted benchmark or demo run from the browser. |
| Log-processing app | Application-level comparison of eight communication mechanisms. |
| Platform and evidence | Machine capabilities and the tracing evidence, with the limits stated. |
| Chart / Table toggle | Every chart has a table view. Light and dark themes are both validated for contrast and colour-blind safety. |

## Technology Stack

| Component | Technology |
| --- | --- |
| Language | C++20 |
| Compiler | Microsoft Visual C++ (MSVC) |
| Operating system interfaces | Win32 API and Winsock2 |
| Asynchronous I/O | I/O Completion Ports, OVERLAPPED I/O, Windows I/O Ring (where supported) |
| Build system | CMake and Ninja |
| Automated tests | CTest (C++) and Python `unittest` |
| Data analysis | Python, pandas, Matplotlib |
| Dashboard | Flask, HTML, CSS and JavaScript (no CDN, no external fonts) |
| Kernel tracing | Event Tracing for Windows (ETW), optional, needs administrator rights |
| Version control | Git and GitHub |

Main Windows interfaces used: `CreateProcessW`, `WaitForSingleObject`, `WaitForMultipleObjects`, `CreateNamedPipeW`, `ConnectNamedPipe`, `ReadFile`, `WriteFile`, `WSASend`, `WSARecv`, `CreateFileMappingW`, `MapViewOfFile`, `UnmapViewOfFile`, `CreateEventW`, `SetEvent`, `CreateIoCompletionPort`, `GetQueuedCompletionStatusEx`, `CancelIoEx`, `CreateWaitableTimerW`, `QueryPerformanceCounter`, `GetProcessTimes`, `GetProcessMemoryInfo`, Interlocked operations, and `CreateIoRing`, `BuildIoRingReadFile`, `SubmitIoRing` where available. Full list: [`docs/windows_api_reference.md`](docs/windows_api_reference.md).

## System Architecture

```mermaid
flowchart TD
    W[Workload generator or log reader] --> O[JACO-X optimizer]
    F[Holt forecaster and uncertainty band] --> O
    C[Calibration table] --> O
    O -->|batch, wait, depth, notification| B[Adaptive batching engine: DRAB]
    O -->|migrate?| M[Migration engine: CAMO and state machine]
    B --> T{Unified transport interface}
    M --> T
    T --> P[Named pipe]
    T --> S[Loopback socket]
    T --> H[Shared memory]
    P --> R[Consumer process]
    S --> R
    H --> R
    R --> V[Integrity check: CRC, sequence, order]
    M <-->|control channel| R
    R --> X[Telemetry: latency, CPU, memory, calls]
    X --> F
    X --> D[Results JSON]
    D --> A[Python analysis and plots]
    A --> U[Flask dashboard]
```

The producer runs the optimizer. The consumer verifies every frame and sends feedback on a separate control channel, which is also the channel that coordinates migration. Telemetry feeds both the forecaster and the saved results.

## Project Structure

```text
kernivex_Adaptive_Kernel_Interaction_Optimization_OS_Project/
├── README.md
├── include/kernivex/             # Public C++ headers
│   ├── core/  io/  memory/  optimization/  process/
│   └── protocol/  runtime/  telemetry/  transport/  workload/
├── src/
│   ├── core/                     # Errors, CLI parsing, clock, JSON writer, logging
│   ├── process/                  # Child processes, control channel, sessions
│   ├── transport/                # Pipe, socket and shared-memory transports
│   ├── protocol/                 # Frame header, CRC-32, frame parser
│   ├── memory/                   # Memory budget, bounded queue, buffer pool
│   ├── io/                       # Completion port, overlapped operations, file reader
│   ├── optimization/             # DRAB, CAMO, JACO-X, forecaster, calibration, threshold policy
│   ├── runtime/                  # Benchmark, data session, migration, contention, log records
│   ├── telemetry/                # Capability probes, histograms, process statistics
│   └── workload/                 # Deterministic workload generator
├── apps/
│   ├── bench/                    # kernivex_bench: benchmark runner
│   ├── demo/                     # kernivex_demo: log-processing application
│   ├── consumer/                 # kernivex_consumer: child process
│   └── load/                     # kernivex_load: CPU and memory contention helper
├── tests/                        # C++ unit, integration, migration, fault-injection tests
├── probes/                       # Windows capability probe
├── tools/etw/                    # Optional ETW probe (needs administrator rights)
├── scripts/
│   ├── run_benchmarks.py         # Benchmark campaign runner
│   ├── analyze_results.py        # Paired bootstrap analysis
│   ├── calibrate.py              # Best fixed configuration from calibration runs
│   ├── plot_results.py           # Figures
│   ├── run_demo_comparison.py    # Log-processing comparison (8 mechanisms)
│   ├── run_final_evaluation.ps1  # Full evaluation, start to finish
│   ├── package_final_evidence.py # Evidence zip
│   └── verify_*.ps1              # Per-stage verification scripts
├── dashboard/
│   ├── app.py  runner.py         # Flask server and run launcher
│   ├── test_dashboard.py         # 22 dashboard tests
│   └── static/                   # index.html, style.css, kx.js, charts.js, views_*.js, boot.js
├── benchmarks/
│   ├── profiles/experiments.json # Experiment definitions
│   └── calibration/              # Calibration tables
├── results/curated/              # Small reviewed evidence that is committed

```

Build folders, virtual environments, executables, private logs and `__pycache__` are local files, not source code, and are not committed.

## Installation and Setup

These instructions use Windows PowerShell. Run commands from the project root unless a different folder is given.

### 1. Requirements

- Windows 10 or 11, x64
- Visual Studio with the **Desktop development with C++** workload (MSVC x64 tools) and Windows SDK 10.0.26100
- CMake 3.25 or newer and Ninja
- Python 3.10 or newer
- About 8 GB of RAM. No GPU, cloud or external dataset is needed.

Check the tools:

```powershell
cmake --version
ninja --version
python --version
```

### 2. Open a compiler-ready terminal

The compiler is only on the PATH inside a Visual Studio developer prompt. Open **x64 Native Tools Command Prompt for VS**, go to the project folder, then start PowerShell:

```bat
cd /d D:\kernivex_Adaptive_Kernel_Interaction_Optimization_OS_Project
powershell
```

### 3. Create the Python environment (first time only)

Do this **after** the compiler terminal is open, so the compiler path is not lost.

```powershell
python -m venv .venv
.\.venv\Scripts\Activate.ps1
python -m pip install --upgrade pip
python -m pip install -r requirements.txt
```

Every later session, activate it again before running Python tools:

```powershell
.\.venv\Scripts\Activate.ps1
```

### 4. Check the machine

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\check_environment.ps1
```

This reports the Windows build, compiler, SDK, CMake, Ninja and Python versions.

## Build and Test

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

Expected result:

```text
100% tests passed, 0 tests failed out of 244
```

The build produces four programs in `build\`: `kernivex_bench.exe`, `kernivex_demo.exe`, `kernivex_consumer.exe` and `kernivex_load.exe`.

Use `--parallel 2` on an 8 GB machine; more jobs can run out of memory.

## Running the Programs

### Benchmark

```powershell
.\build\kernivex_bench.exe --mode fixed --transport pipe --workload steady --size 256 --messages 20000 --batch 16 --max-wait-us 500 --seed 1 --json
```

| Option | Values |
| --- | --- |
| `--mode` | `static`, `fixed`, `queue-adaptive`, `drab`, `threshold-migration`, `camo`, `independent`, `jaco`, `predictive`, `jaco-x` |
| `--transport` | `pipe`, `socket`, `shm` |
| `--workload` | `steady`, `bursty`, `mixed`, `alternating`, `deadline`, `slow-consumer` |
| `--size` | Message size in bytes |
| `--messages` | Number of messages |
| `--batch`, `--max-wait-us` | Batch size and maximum batching delay |
| `--calibration` | Calibration table, for the model-based modes |
| `--ablation` | Only valid with `jaco-x` |
| `--seed` | Random seed, for repeatable workloads |
| `--json` | Machine-readable output |

Rules the program enforces: `static` requires `--batch 1`, and `static` and `queue-adaptive` require `--max-wait-us 0`.

### Log-processing application

```powershell
.\build\kernivex_demo.exe --generate-lines 20000 --mode jaco-x --transport pipe --calibration .\benchmarks\calibration\default.json --json
```

The demo generates a log, sends it from a producer process to a consumer process through the chosen transport, and produces classified, filtered and aggregated results.

### Exit codes

| Code | Meaning |
| --- | --- |
| 0 | Success |
| 1 | Runtime error |
| 2 | Usage error (bad option) |
| 3 | Integrity failure (loss, duplication, ordering or checksum error) |
| 4 | Timeout |
| 5 | Capability unsupported on this machine |
| 6 | Migration outcome ambiguous |

## Dashboard

Activate the virtual environment, then start the local server:

```powershell
python .\dashboard\app.py
```

Open <http://127.0.0.1:5000> and press **Ctrl+F5** the first time so the browser loads the newest files. Pick a result set (for example the `D2-…` set) from the selector in the header.

The dashboard is local only:

- It accepts requests only for `127.0.0.1` and `localhost`.
- Starting a run needs a custom request header, JSON, and a body under 4096 bytes.
- Only whitelisted programs, modes and number ranges can be launched, one run at a time.
- A strict content policy blocks external scripts, styles, fonts and images.

## Reproducing the Experiments

Run these on an idle, plugged-in laptop.

| Goal | Command |
| --- | --- |
| Rehearsal (about one fifth of the work) | `powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run_final_evaluation.ps1 -Quick` |
| Full final evaluation | `powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run_final_evaluation.ps1` |
| Application comparison (8 mechanisms, same log) | `python .\scripts\run_demo_comparison.py --repeats 5 --lines 200000 --output <new folder>` |
| Redraw figures | `python .\scripts\plot_results.py --input results\curated\<folder>` |

The full evaluation does the following, in order:

1. Checks the environment and runs the 244 tests.
2. Calibrates (192 native runs) and writes `benchmarks\calibration\final.json`.
3. Runs the standard profile (720 runs), the ablation profile (420 runs) and the contention profile (270 runs).
4. Runs the application comparison (5 seeds of 200,000 log lines).
5. Records the capability and ETW evidence.
6. Analyzes everything, draws the figures and packs an evidence zip.

Calibration workloads and held-out evaluation seeds are kept separate. A run is accepted only if it shows zero loss, duplication, ordering errors and checksum failures.

## Results

All numbers below come from the final evaluation (D2): **1,410 runs, all accepted, 0 issues**, plus the application comparison. The machine used the Windows *Balanced* power plan, so absolute times are not best-case. Comparisons between policies were all run under the same conditions.

### Paired P99 latency, standard profile

Each comparison covers 12 cells (6 workloads × 2 message sizes). A cell is **better** if the whole 95% interval is below zero, **worse** if the whole interval is above zero, otherwise **inconclusive**.

| Comparison | Better | Worse | Inconclusive |
| --- | ---: | ---: | ---: |
| JACO vs independent optimization | 0 | 8 | 4 |
| Predictive vs reactive JACO | 3 | 0 | 9 |
| JACO-X vs predictive | 6 | 0 | 6 |
| JACO-X vs best fixed calibrated configuration | 0 | 6 | 6 |

### Component and application results

| Question | Finding |
| --- | --- |
| RQ1 batching | Calibrated fixed batching reduced submissions per message against static pipe in all 12 cells. |
| RQ2 migration | Threshold migration against static pipe on P99: 4 better, 8 worse. |
| RQ4 ablation | Removing one JACO-X component at a time gave no consistent win. Removing prediction or hysteresis was worse in 2 of 12 cells, removing migration was better in 2 and worse in 2, and removing uncertainty changed nothing clearly. |
| RQ5 application | In the log-processing application, JACO-X was faster than static pipe and static socket, and slower than static shared memory and calibrated fixed batching. |

Application comparison (median of 5 seeds, 200,000 lines):

| Mechanism | Elapsed time | P99 (µs) | Lines per second |
| --- | ---: | ---: | ---: |
| static shared memory | 0.826 s | 1379.4 | 242,246 |
| fixed (calibrated) | 0.830 s | 1478.9 | 241,053 |
| independent | 1.481 s | 5723.3 | 135,084 |
| CAMO | 1.472 s | 6136.2 | 135,840 |
| JACO-X | 1.503 s | 5955.7 | 133,028 |
| DRAB | 2.055 s | 5838.4 | 97,304 |
| static pipe | 2.401 s | 6322.1 | 83,295 |
| static socket | 9.395 s | 13334.1 | 21,289 |

### What this means

- Batching and choosing a suitable transport are large, clear improvements over naive one-message-per-call communication.
- The central hypothesis was **not supported** on the test laptop. The full JACO-X system did not beat a well-calibrated fixed configuration, and joint control was worse than independent control in most cells. Prediction and the uncertainty term helped against the other adaptive policies in some cells and hurt in none.
- Many comparisons are inconclusive and are reported as inconclusive.
- This is a valid result for a project that promised "performance improvements will be established through measurement rather than assumed". The documents explain the likely reasons and the conditions where each technique does help.

## Operating System Concepts Covered

- User-mode and kernel-mode interaction, and the cost of system calls
- Process creation and management
- Interprocess communication: pipes, sockets and shared memory
- Multithreading, synchronization, atomic operations and race conditions
- Deadlock avoidance (bounded waits, flush at ring-full, migration timeouts)
- Resource allocation, memory mapping and buffer management
- I/O request scheduling and asynchronous I/O
- Performance monitoring and optimization

The system performs application-level I/O scheduling. It does not replace the Windows CPU scheduler.

## Tests

| Layer | What is checked |
| --- | --- |
| C++ unit and integration (CTest, 244 tests) | Clock, errors, handles, JSON, operations, memory budget, buffer pool, framing and CRC, sessions, all three transports, benchmark runner, I/O and completion ports, migration (all six directions and stress), CAMO, forecaster, DRAB, JACO-X, capability probes |
| Fault injection | Partial transfers, peer shutdown, migration timeouts, corrupted frames, interrupted operations |
| Integrity | No message loss, duplication, ordering error or data corruption in supported normal operation |
| Resource leaks | Handles and memory are checked after sessions end |
| Experiment tools (Python) | Analysis, calibration, runner and plot scripts |
| Dashboard (22 tests) | API routes, path safety, whitelisting, no process or machine details exposed, no inline scripts or styles |

Run everything:

```powershell
ctest --test-dir build --output-on-failure
python .\dashboard\test_dashboard.py
```

Per-stage scripts such as `scripts\verify_m20.ps1` run the relevant checks and start the dashboard once as a smoke test.

## Troubleshooting

### `'ninja' was not found` or the compiler is not found

The compiler terminal lost its PATH, usually because a virtual environment was created or activated first. Open a new **x64 Native Tools Command Prompt for VS**, start `powershell`, build, and only then activate `.venv`.

### PowerShell says a script is not digitally signed, or flags are not recognised

Start scripts through PowerShell with the bypass option, never by typing the flags alone:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run_final_evaluation.ps1 -Quick
```

### The dashboard shows empty drop-down boxes or old pages

Press **Ctrl+F5**. If you updated from an older version, delete the removed files:

```powershell
del dashboard\static\app.js
del dashboard\static\run.js
```

### The dashboard says a run argument is invalid

Some options are tied together by the program: `--ablation` only with `jaco-x`, `--batch 1` for `static`, `--max-wait-us 0` for `static` and `queue-adaptive`. The run lab applies these rules for you.

### A benchmark exits with code 5

The machine does not support a requested capability (for example Windows I/O Ring). Run the capability probe and choose a supported configuration.

### The build runs out of memory

Use at most two build jobs: `cmake --build build --parallel 2`.

### The ETW trace is blocked (error 5)

Kernel tracing needs administrator rights, which the project does not use. This is expected and recorded in the evidence. See [Security and Current Limitations](#security-and-current-limitations).

## Security and Current Limitations

- The runtime supports **two cooperating processes** and a unified communication API. Extra producers and fairness mechanisms are future work.
- Deadlines are **soft** latency goals, not hard real-time guarantees.
- Communication resources are local and restricted to the cooperating processes. Inputs from the network or from files are validated, and frames with a bad checksum or sequence are rejected.
- There is no arbitrary process-crash recovery and no distributed exactly-once delivery. If a migration cannot be completed safely, the session reports a failure rather than risking duplicates or corruption.
- **Kernel system-call and context-switch counts are not available.** They need an ETW trace, Windows refused it without administrator rights (Win32 error 5), and the project forbids administrator use. Win32 call counts, I/O submissions and completion retrievals are measured and reported instead, and the gap is documented. Win32 calls and kernel system calls are never presented as the same thing.
- The results come from one laptop on the Balanced power plan. Other hardware may behave differently.
- The dashboard runs only on `127.0.0.1` and launches only whitelisted runs.
- Only documented Windows APIs are used. There is no kernel driver, no undocumented system call and no change to the operating system.



