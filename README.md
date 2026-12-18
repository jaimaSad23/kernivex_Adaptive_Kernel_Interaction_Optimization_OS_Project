# KERNIVEX

**A Predictive and Uncertainty-Aware Joint Optimization Runtime for Adaptive I/O Batching and Dynamic Interprocess Communication on Windows**

CSE323 Operating Systems project · native Windows · C++20 · MSVC · CMake/Ninja

> **Status (18 December 2026):**
> - **M01 done** (locally verified, committed and pushed): MSVC x64 + CMake + Ninja build, 40/40 CTest tests, Windows capabilities verified (8/8 standalone, 11/11 integrated, I/O Ring read submission supported, ETW unverified). See `docs/environment_report.md`.
> - **M02 locally verified on Windows (77/77 CTest tests, 17 Dec 2026); commit pending:** RAII owners for handles/sockets/views, QPC clock with overflow-safe conversions and a cross-process ordering test, structured errors, extended CLI parser, hardened JSON writer, stderr logging, and the ownership foundation for asynchronous I/O; 77 CTest tests passed; `docs/windows_api_reference.md`.
> - **M03 locally verified (0.3.0):** 98/98 tests passed, 21 new tests passed three times. Frame codec, incremental parser, sequence validation, reusable buffers, budget and bounded queue. See `docs/development_status.md` section 13.
> - **M04 locally verified (0.4.0):** 118/118 tests passed, all 20 new cases repeated three times. Secure sessions, process creation, independent control pipe, handshake and bounded cooperative shutdown. Git checkpoint not confirmed.
> - **M05–M07 locally verified (0.7.0):** 133/133 full CTest tests passed on Windows, 15/15 transport cases, including three 100,000-message cross-process integrity tests. Git checkpoint not confirmed.
> - **M08–M09 locally verified (0.9.0):** 151/151 tests passed on Windows after correcting the platform-header include order; paced workloads, measured benchmark results, static/fixed/queue-adaptive batching, four SHM notification policies.
> - **M10–M10B locally verified (0.10.0):** 164/164 tests passed after the SDK compatibility fix. The verbose native I/O Ring test reported 20 reads, 5 submissions, 20 completions, zero IOCP completions and zero fallback. Real IOCP pipe/TCP and adaptive independent file reads are operational in the tested cases. No ETW syscall measurements yet.
> - **M11–M12 locally verified (0.12.0):** 70/70 build steps, 178/178 CTest cases in 23.19 s. Real/generated log-processing, native I/O Ring/IOCP file order, DRAB feedback and timer calibration. Manual 20,000-line demo verified count, checksum and summary; 12 soft deadline misses and batch size 1 under measured timer guard.
> - **M13 locally verified (0.13.0):** after a counter-invariant test correction, all 13 M13 cases passed (3.78 s), full 191/191 in 24.66 s. All six migration directions, precommit rollback/retry, ambiguous ACK, backpressure and 100 committed migrations passed. Manual 120000-record threshold run: 5 commits, 0 rollback, checksum true, zero deadline misses.
> - **M14 locally verified (0.14.0):** all 7 M14 tests passed; full 198/198 in 30.74 s. Manual provisional CAMO: one committed migration, zero rollback, zero soft deadline misses, 120000 records and intact checksum.
> - **M15 native-verified (0.15.0):** causal Holt forecasts, horizon-aligned residuals, empirical uncertainty bounds, measured calibration runner and optional calibrated CAMO. 205/205 tests passed and 64 native calibration runs completed. JACO-X, experiments, ETW and dashboard remain planned.

---

## 1. What KERNIVEX is (in one paragraph)

KERNIVEX is a reusable **user-space library** that helps **two cooperating Windows processes** send messages to each other efficiently. It can carry messages over three local transports (**named pipes**, **loopback TCP on 127.0.0.1**, and **shared memory**). It decides **how many messages to group into one send (batching)**, **how long to wait for a batch to fill**, **how many independent I/O operations may be outstanding**, **how to notify the other side**, and **when it is worth switching transport while running (live migration)**. A predictor forecasts the near-future workload from past observations only and estimates how uncertain that forecast is; the JACO-X optimizer scores whole configurations jointly and picks a safe one. A real **log-processing application** demonstrates the library, and a benchmark tool plus analyzer and a local dashboard show the results.

## 2. What KERNIVEX is **not**

- Not a new operating system, kernel driver, CPU scheduler or system-wide syscall interceptor.
- Not a hard real-time system (no guaranteed deadlines; deadlines are *soft* and misses are measured).
- No WSL, Docker, database, GPU or cloud computing. No administrator rights for normal use.
- Not a claim of research novelty: the research gap is a **hypothesis** to be tested (see `docs/literature_review.md`).

## 3. Planned repository layout

Items marked *(M00)* exist now. Everything else is planned and will appear in later milestones.

```
CMakeLists.txt                 root build file (M01)
probes/                        standalone capability probe, verified locally (M01)
scripts/check_environment.ps1  read-only environment check (M01)
README.md                      this file (M00)
.gitignore                     (M00)
requirements.txt               Python packages for the dashboard (M00)
docs/                          specification and guides (M00)
  project_spec.md  proposal.md  architecture.md  requirements.md
  algorithms.md    migration_protocol.md  testing.md
  literature_review.md  beginner_guide.md  development_status.md
  environment_report.md        verified environment and capabilities (M01)
  windows_api_reference.md     Windows APIs used and planned (M02)
include/kernivex/              public C++ headers (planned)
src/                           library implementation (planned)
apps/demo/                     log-processing demo -> build/kernivex_demo.exe (M11, locally verified)
apps/bench/                    benchmark tool      -> build/kernivex_bench.exe (CLI exists)
apps/consumer/                 internal child      -> build/kernivex_consumer.exe (M04)
tests/                         unit and integration tests run by CTest (planned)
benchmarks/                    benchmark profiles and calibration inputs (planned)
scripts/                       benchmark runner and analyzer (Python, planned)
dashboard/                     Flask dashboard on localhost (planned)
results/curated/               small curated evidence that IS committed (planned)
```

## 4. Build and run commands

The build and runtime are locally verified through M17. M18 awaits native verification. Python experiment tools and dashboard remain planned.

```powershell
# In a 64-bit (x64) Visual Studio Developer PowerShell, from the repository root
# (how to open one: docs/beginner_guide.md Part C.0). `cl` must say "for x64".
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
ctest --test-dir build -L m02 --output-on-failure   # only the M02 tests
ctest --test-dir build -L m03 --output-on-failure   # only the M03 tests
ctest --test-dir build -L m04 --repeat until-fail:3 --output-on-failure
ctest --test-dir build -L transport --output-on-failure
ctest --test-dir build -L benchmark --output-on-failure

.\build\kernivex_bench.exe --help
.\build\kernivex_demo.exe --help

.\build\kernivex_bench.exe --probe-capabilities
.\build\capability_probe.exe

# M08–M09 benchmark smoke runs:
.\build\kernivex_bench.exe --mode static --transport pipe --messages 1000 --json
.\build\kernivex_bench.exe --mode fixed --transport socket --workload bursty --batch 16 --messages 10000 --json
.\build\kernivex_bench.exe --mode queue-adaptive --transport shm --notify grouped --messages 10000 --json

# M10–M10B:
.\build\kernivex_bench.exe --mode fixed --transport pipe --exec iocp --batch 16 --messages 10000 --json
.\build\kernivex_bench.exe --mode fixed --transport socket --exec iocp --batch 16 --messages 10000 --json
ctest --test-dir build -R m10b_ring_group_or_fallback -V

# M11–M12 (native verification passed):
.\build\kernivex_demo.exe --generate-lines 20000 --mode fixed --transport pipe --exec iocp --batch 16 --json
# For an existing UTF-8/ASCII log file in the documented format:
.\build\kernivex_demo.exe --input logs.txt --mode drab --transport shm --file-backend ioring --queue-depth 8 --json
.\build\kernivex_bench.exe --mode drab --transport shm --messages 10000 --workload bursty --deadline-us 5000 --json
ctest --test-dir build -R m11_file_order_ring_and_iocp -V
ctest --test-dir build -R m12_timer_calibration -V

# Planned (not implemented yet):
python scripts\run_benchmarks.py --profile smoke --repeats 1
python scripts\analyze_results.py --input results\raw --output results\curated
python dashboard\app.py        # then open http://127.0.0.1:5000
```

The full command-line contract is in `docs/project_spec.md` §6.

## 5. Documentation map

| Document | What it answers |
|---|---|
| `docs/project_spec.md` | The single summary of scope, CLI contract, roadmap and risks |
| `docs/proposal.md` | Short faculty proposal |
| `docs/requirements.md` | Numbered functional and non-functional requirements |
| `docs/architecture.md` | Modules, threads, data formats, state machines and invariants |
| `docs/algorithms.md` | DRAB, CAMO, the forecaster/uncertainty estimator and JACO-X |
| `docs/migration_protocol.md` | How a live transport switch works without losing messages |
| `docs/testing.md` | Test plan, benchmark plan, baselines and ablations |
| `docs/literature_review.md` | Verified references and the research-gap hypothesis |
| `docs/beginner_guide.md` | Plain-English concepts and viva questions |
| `docs/environment_report.md` | The laptop's verified toolchain and Windows capabilities |
| `docs/windows_api_reference.md` | Every Windows API used or planned, with ownership rules and Microsoft links |
| `docs/development_status.md` | What is actually verified, with evidence |

## 6. Honesty and academic-integrity rules

- Results and screenshots are never invented. Benchmark numbers appear only after they are produced on the author's laptop.
- A feature counts as *working* only when `docs/development_status.md` shows local evidence for it.
- This project was developed with help from an AI assistant (Claude). The author is responsible for understanding and being able to explain every claimed feature; follow your university's AI-use policy and disclose this assistance where required.

## 7. License

Not yet chosen. Until a license file is added, all rights are reserved by the author.

### M13 Windows verification (passed)

```powershell
ctest --test-dir build-m09 -L m13 --output-on-failure
.\build-m09\kernivex_bench.exe --mode threshold-migration --transport pipe --workload alternating --messages 120000 --deadline-us 5000 --json
```
The threshold baseline is synchronous only. Migration count depends on measured enqueue-attempt rate; a zero count is not proof of a fault. See the explicit native tests for all six transport pairs.

### M14 CAMO verification (passed)

```powershell
ctest --test-dir build-m09 -L m14 -V
.\build-m09\kernivex_bench.exe --mode camo --transport pipe --workload alternating --messages 120000 --deadline-us 5000 --json
```
CAMO without a calibration file reports its provisional model in JSON and can decide not to migrate. No speedup claim yet.


### M15 calibration and causal forecasting (native gate pending)

```powershell
ctest --test-dir build-m09 -L m15 -V
python .\scripts\calibrate.py --self-test
python .\scripts\calibrate.py --bench .\build-m09\kernivex_bench.exe --output .\benchmarks\calibration\default.json --messages 6000 --seeds 1000
.\build-m09\kernivex_bench.exe --mode camo --transport pipe --workload alternating --messages 120000 --deadline-us 5000 --calibration .\benchmarks\calibration\default.json --json
```

Run the full suite before calibrating. The quick sweep uses 64 native fixed
runs (32 profiles); raw JSONL and machine-specific model are generated locally.
The explicit calibration path is required to use measured models at M15.
CAMO reports causal forecast readiness, errors, coverage and shifts.
A zero migration count can be valid. Compare repeated evaluation runs with
disjoint seeds before drawing conclusions.

### M16 comparison modes

Run `powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\verify_m16.ps1` from the project root in x64 Developer PowerShell. This uses the existing M15 calibration and compares independent, reactive JACO and predictive JACO under matching caps. See docs/development_status.md section 22 for the objective and measured proxies.

### M17 JACO-X

Use `powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\verify_m17.ps1` from the project root in x64 Developer PowerShell. It uses the existing M15 calibration, runs CTest and saves matched IPC and file comparisons to logs. See docs/development_status.md sections 22.1 and 23 for the M16 results and M17 model assumptions.

### M18 repeatable experiments

Use `scripts/verify_m18.ps1` to build, test and run the smoke matrix, then run with `-ProfileName standard` for the repeated evaluation. See `benchmarks/profiles/README.md`. The curated M17 summary is in `results/curated/evidence/M17-windows-summary.csv`.

### M20 results dashboard

Run `powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\verify_m20.ps1` with the venv active. It uses the existing 720-run M18 summary. Open http://127.0.0.1:5000. See dashboard/README.md.
