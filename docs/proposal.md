# Project Proposal — KERNIVEX

**Course:** CSE323 Operating Systems
**Student:** *(write your name and student ID here before submitting)*
**Date:** 16 December 2026 · **Version:** 0.1 (M00 draft)

## Title

KERNIVEX: A Predictive and Uncertainty-Aware Joint Optimization Runtime for Adaptive I/O Batching and Dynamic Interprocess Communication on Windows

## 1. Problem

When two processes on the same computer exchange many small messages, much of the cost is not the data itself but the fixed work around each operation: entering the kernel, waking the other process, and completing asynchronous I/O. Sending messages in batches reduces that work, but holding messages to fill a batch increases latency. Windows also offers several local IPC mechanisms — named pipes, loopback TCP and shared memory — with different cost profiles, and the best choice changes as the workload changes. Most applications fix these choices once, by hand.

## 2. Objectives

1. Build a reusable native Windows C++20 library that carries framed messages between two cooperating processes over named pipes, loopback TCP and shared memory, with bounded memory and verified FIFO order and integrity.
2. Implement adaptive batching (**DRAB**) and safe live transport migration with a migration-cost policy (**CAMO**).
3. Implement a causal short-term workload forecaster with uncertainty estimation, and a joint configuration optimizer (**JACO-X**) that chooses transport, batch size, maximum wait, eligible I/O depth and notification strategy together.
4. Evaluate, with reproducible benchmarks and ablations, whether joint, predictive, uncertainty-aware selection beats independent selection under fluctuating workloads.
5. Demonstrate practical use with a log-processing application, and present results in a local dashboard.

## 3. Scope

**In scope:** user-space library; process lifecycle; three transports; fixed, queue-adaptive and DRAB batching; OVERLAPPED/IOCP execution mode; migration protocol; CAMO; forecasting and uncertainty; JACO-X and its ablations; instrumentation; tests; benchmark runner, analyzer, Flask dashboard; documentation.
**Capability-dependent:** ETW verification (needs elevated or Performance Log Users rights; done as a separate run), Windows I/O Rings extension (needs Windows 11, build 22000+).
**Out of scope:** kernel drivers, a new OS or scheduler, syscall interception, hard real-time guarantees, crash-proof exactly-once delivery, remote networking, WSL/Docker/GPU/cloud.

## 4. Method

- **Platform:** native Windows, MSVC, CMake/Ninja, CTest; Python standard library for analysis; Flask and vanilla HTML/CSS/JS for the dashboard.
- **Correctness first:** documented Win32 APIs only; RAII ownership of handles and pending I/O; bounded queues and timeouts; a 40-byte frame header with sequence number, epoch and CRC-32; a drain-boundary migration protocol that rolls back before commit and fails closed if the commit is ambiguous.
- **Optimization:** offline calibration measures each transport's costs; online observations correct the model; the forecaster predicts load from past data only; JACO-X searches a bounded set of feasible configurations, adds an uncertainty penalty and hysteresis, and falls back to a safe default when unsure.

## 5. Evaluation plan

- **Workloads:** steady, bursty, mixed sizes, alternating phases, soft deadlines, slow consumer — all seeded and reproducible.
- **Policies compared:** static transports, best fixed calibrated configuration, queue-only adaptive batching, threshold migration, DRAB, CAMO, independent policies, reactive JACO, predictive JACO, full JACO-X; plus ablations that isolate prediction, uncertainty, queue depth and notification strategy.
- **Metrics:** P50/P95/P99 latency, throughput, CPU time, application buffer memory, submission and notification counts, soft-deadline misses, migration count and pause time, and controller overhead. NT syscall and context-switch counts only where ETW provides reliable, attributed data.
- **Rigor:** repeated runs, separate calibration and evaluation seeds, medians with spread; integrity must be 100% or the run is invalid. No fabricated results.

## 6. Expected deliverables

Source code and tests; `kernivex_demo.exe` and `kernivex_bench.exe`; benchmark runner, analyzer and dashboard; curated results; architecture, algorithm, protocol and testing documentation; a beginner guide and viva notes.

## 7. Timeline (8 weeks, tentative)

Week 1 specification and build skeleton → Weeks 2–3 protocol, process lifecycle and the three transports → Week 4 batching, IOCP, demo app → Week 5 DRAB and migration → Week 6 CAMO, forecasting, independent and JACO baselines → Week 7 JACO-X, ablations, analysis, ETW → Week 8 dashboard, final evaluation and report. Detailed table: `docs/project_spec.md` §8.

## 8. Risks

ETW permissions, I/O ring availability, timer resolution, an 8 GB laptop, measurement noise and scope size. Mitigations are listed in `docs/project_spec.md` §9.

## 9. Related work and novelty statement

Slipstream (USENIX ATC 2015) transparently swapped TCP connections between co-located endpoints onto faster local transports; FlexSC (OSDI 2010) batched system calls asynchronously to cut mode-switch costs; Clipper (NSDI 2017) batched requests adaptively under latency objectives; Jasny et al. (arXiv 2025) studied when io_uring's batched asynchronous I/O actually helps database systems. KERNIVEX's possible contribution — *joint*, predictive, uncertainty-aware configuration of transport, batching, I/O depth and notification on Windows — is treated as a **hypothesis to test**, not established novelty. See `docs/literature_review.md`.

## 10. Academic integrity

All results will come from the student's own runs. AI assistance (Claude) is used for design discussion and code drafting; it will be disclosed according to the university's AI-use policy, and the student will be able to explain every claimed feature.
