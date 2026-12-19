# KERNIVEX

**A predictive, uncertainty-aware runtime that adapts how two Windows programs talk to each other.**

[![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-0078D4)](#requirements)
[![Language](https://img.shields.io/badge/C%2B%2B-20-00599C)](#requirements)
[![Build](https://img.shields.io/badge/build-CMake%20%2B%20Ninja%20%2B%20MSVC-informational)](#build-and-test)
[![Tests](https://img.shields.io/badge/CTest-244%20tests-brightgreen)](#build-and-test)

KERNIVEX is a university project for **CSE323 – Operating Systems**. It is a native
Windows library (C++20, Win32) that sends messages between two cooperating processes
and keeps choosing the cheapest way to do it while the workload changes. It is built
to answer one honest research question:

> *Does deciding the transport, batch size, wait time, queue depth and notification
> method **together**, using a short-term forecast and a measure of how much to trust
> it, beat tuning each of them separately?*

The project was proposed under the name *NexusOS-X* and renamed KERNIVEX.
It does **not** replace the Windows kernel or scheduler, needs no driver and no
administrator rights, and makes no claim to invent batching, shared memory or
asynchronous I/O.

---

## What it does

| Area | What KERNIVEX provides |
|---|---|
| **Three transports** | Named pipes, loopback TCP sockets and shared memory behind one interface |
| **Adaptive batching** | Groups messages into fewer sends; fixed, queue-length, and the deadline-aware **DRAB** policy |
| **Live transport migration** | Switch pipe, socket or shared memory while running, with epochs, sequence numbers, receiver acknowledgements, rollback before commit, and a clean error if the outcome is unclear. All six directions are tested |
| **Cost-aware switching** | **CAMO** only migrates when the expected gain beats the migration cost, with hysteresis and cooldown |
| **Asynchronous I/O** | I/O Completion Ports with batched completion retrieval, plus Windows I/O Ring file reads where the OS supports them |
| **Prediction and uncertainty** | Lightweight Holt forecasting with an empirical error band, so the optimizer can refuse risky changes |
| **Joint optimizer** | **JACO-X** scores whole configurations against latency, system calls, CPU, memory, deadlines, migration cost and uncertainty |
| **Safe resource use** | Memory budget, bounded queues, reusable buffers and backpressure |
| **Integrity** | 40-byte frame header, CRC-32, sequence checks: no loss, duplication or reordering in normal runs and during migration |
| **Real application** | A multi-process log-processing pipeline that runs over any transport or policy |
| **Evidence tooling** | Reproducible benchmark runner, paired-bootstrap analysis, plots and a local dashboard |

## How it fits together

```
        producer process                              consumer process
 ┌───────────────────────────┐                 ┌───────────────────────────┐
 │ workload / log reader     │                 │ receiver + integrity check│
 │        │                  │                 │            ▲              │
 │ ┌──────▼──────────────┐   │  control pipe   │            │              │
 │ │ JACO-X optimizer     │◄──┼─ (migration,   ─┼────────────┤              │
 │ │ forecast+uncertainty │   │   feedback)     │            │              │
 │ │ DRAB · CAMO          │   │                 │            │              │
 │ └──────┬──────────────┘   │                 │            │              │
 │  batch / wait / depth     │   data path     │            │              │
 │        └─────────────────►│ pipe │ socket │ shm ─────────►┘              │
 └───────────────────────────┘                 └───────────────────────────┘
```

## Results at a glance

These numbers come from the **M18 standard experiment**: 720 integrity-checked runs,
6 workloads, 2 message sizes, 5 evaluation seeds, compared with paired bootstrap
intervals on P99 latency. They are reported as measured.

| Comparison (P99 latency) | Better | Worse | Inconclusive |
|---|---:|---:|---:|
| JACO vs independent optimization | 0 | 3 | 9 |
| Predictive JACO vs reactive JACO | 0 | 0 | 12 |
| JACO-X vs predictive JACO | 3 | 0 | 9 |
| JACO-X vs best fixed calibrated configuration | 0 | 5 | 7 |

**What this means, honestly:**

- Batching and choosing a suitable transport clearly beat naive one-message-per-call
  communication.
- The central hypothesis, that joint optimization beats a well-calibrated fixed
  configuration, was **not supported** on the test laptop. Prediction and the
  uncertainty term helped in a few cases against the other adaptive policies, but
  never beat the best fixed setup.
- Many comparisons are *inconclusive*. They are reported that way, not rounded up.
- Kernel system-call and context-switch counts need Event Tracing for Windows with
  administrator rights. Windows refused the trace (error 5), and the project forbids
  administrator use, so Win32 call counts are reported instead and the gap is
  documented.
- The M18 socket numbers were measured before the socket send path was changed to
  gather-write. A final re-evaluation on the finished code is run with
  `scripts/run_final_evaluation.ps1`; old and new numbers are never mixed.

## Requirements

- Windows 10 or 11, x64 (developed on Windows 11)
- Visual Studio with the C++ x64 tools (MSVC 19.4x or newer) and Windows SDK 10.0.26100
- CMake 3.25+ and Ninja
- Python 3.10+ for the analysis tools and dashboard (`pip install -r requirements.txt`)
- About 8 GB RAM; no GPU, cloud or external dataset

## Build and test

Open an **x64 Native Tools / Developer Command Prompt**, then start PowerShell:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

Expected result: **100% tests passed, 0 tests failed out of 244**.

For the Python parts, create and activate a virtual environment first:

```powershell
python -m venv .venv
.\.venv\Scripts\Activate.ps1
python -m pip install -r requirements.txt
```

## Try it

**Run one benchmark** (JSON output, with integrity checks built in):

```powershell
.\build\kernivex_bench.exe --mode fixed --transport pipe --workload steady --size 256 --messages 20000 --batch 16 --max-wait-us 500 --seed 1 --json
```

**Run the log-processing demo** on a generated log, using the JACO-X policy:

```powershell
.\build\kernivex_demo.exe --generate-lines 20000 --mode jaco-x --transport pipe --calibration .\benchmarks\calibration\default.json --json
```

**Open the dashboard** (local only, `127.0.0.1`):

```powershell
python .\dashboard\app.py
```

Then browse to <http://127.0.0.1:5000>. You can start one whitelisted run at a time and
explore the curated results (policy comparison, paired P99 intervals, workload filters).

> If PowerShell refuses to run a `.ps1` script, start it with
> `powershell -ExecutionPolicy Bypass -File .\scripts\<name>.ps1`.

## Reproducing the experiments

| Goal | Command |
|---|---|
| Final evaluation rehearsal (about 1/5 of the work) | `powershell -ExecutionPolicy Bypass -File .\scripts\run_final_evaluation.ps1 -Quick` |
| Full final evaluation (calibration, 720 + 420 + 270 runs, demo, plots, evidence zip) | `powershell -ExecutionPolicy Bypass -File .\scripts\run_final_evaluation.ps1` |
| Real-application comparison (8 mechanisms, same log) | `python .\scripts\run_demo_comparison.py --repeats 5 --lines 200000 --output <new folder>` |
| Re-draw figures from an analysed folder | `python .\scripts\plot_results.py --input results\curated\<folder>` |

Run the full evaluation on an idle, plugged-in laptop, and expect it to take a couple of
hours. Calibration workloads and held-out evaluation seeds are kept separate, and
every run is checked for loss, duplication, ordering errors and checksum failures
before it is accepted.

## Repository layout

```
include/kernivex/   public C++ headers (core, transport, protocol, io, optimization, runtime ...)
src/                library: transports, framing, migration, forecasting, DRAB, CAMO, JACO-X
apps/               bench, demo (log processing), consumer (child process), load (contention helper)
tests/              C++ unit, integration, migration, fault-injection and regression tests
scripts/            benchmark runner, analyzer, plots, calibration, verification scripts
dashboard/          Flask dashboard (HTML, CSS, JavaScript)
benchmarks/         experiment profiles and calibration tables
results/curated/    small reviewed evidence that is committed
docs/               specification, architecture, algorithms, migration protocol, testing, guides
probes/, tools/     Windows capability probe and the ETW probe
```

Start with these documents:

- [`docs/architecture.md`](docs/architecture.md) – modules and data flow
- [`docs/algorithms.md`](docs/algorithms.md) – DRAB, CAMO, forecasting and JACO-X
- [`docs/migration_protocol.md`](docs/migration_protocol.md) – the migration state machine
- [`docs/testing.md`](docs/testing.md) – what is tested and how
- [`docs/requirements.md`](docs/requirements.md) – requirement-by-requirement status
- [`docs/beginner_guide.md`](docs/beginner_guide.md) – plain-English explanations and viva questions

## Limits you should know about

- Two cooperating processes; deadlines are **soft**, not hard real-time guarantees.
- Results come from one laptop; other hardware may behave differently.
- No arbitrary crash recovery and no distributed exactly-once delivery. If a migration
  cannot be completed safely, the session reports an error instead of risking
  duplicates or corruption.
- Kernel-level tracing (ETW) needs administrator rights, so it is not part of the
  normal measurements.
- Only documented Windows APIs are used. No undocumented system calls, no kernel
  driver, no changes to the operating system.

## Course information

| | |
|---|---|
| Course | CSE323 – Operating Systems |
| Department | Electrical and Computer Engineering |
| Team | *your names and IDs here* |
| Supervisor | *faculty name here* |

## License

No license has been chosen yet, so all rights are reserved by the authors. Add a
`LICENSE` file (for example MIT) if you want others to reuse the code.
