# M18 experiments

From x64 Developer PowerShell with the project venv active:
```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\verify_m18.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\verify_m18.ps1 -ProfileName standard
```
Set -PowerMode to the actual Windows power setting if known. Keep power and foreground load comparable. All runs are sequential. Smoke executes 24 measurement cells, standard 720, and the extended full IPC matrix 3600. Each cell also runs a separate 10%-size process warm-up. This warms machine paths and caches. The measurement includes controller startup and forecast warm-up. A warm-controller steady-state study would need in-process metric reset.

One seed block contains every configured variant/workload/size, in deterministic shuffled order. Static runs use each transport. The adaptive comparisons start on pipe with matched caps wherever applicable. The fixed reference is selected once from complete matched steady calibration runs by lowest mean P99, with deterministic tie resolution. This is a steady-calibration reference. The across-workload best-J fixed baseline still requires broader calibration. Full extends standard with fixed IOCP pipe/socket, notification and uncertainty controls, and fourteen single-weight sensitivity variants. The separate M17 file-depth experiment supplies file-stage evidence. A1/A5/A6 interventions in the evaluation plan are outside this IPC matrix.

After a stop between cells, rerun with the same -ProfileName and -PowerMode plus -Resume. If interrupted during a cell, inspect its output then add -RetryInterrupted to explicitly archive the partial attempt and repeat it. A recorded native failure is retained and stops the run. Analyze partial results in a fresh output directory to enumerate missing/failed cells. Use a new experiment directory when restarting after a recorded failure or changing the binary/settings.

Direct commands:
```powershell
python scripts/run_benchmarks.py --profile standard --plan-only
python scripts/run_benchmarks.py --profile standard --output results/raw/study1
python scripts/analyze_results.py --input results/raw/study1 --output results/curated/study1
```
summary.json is the machine-readable analysis for the dashboard. runs.csv records per-run metrics, groups.csv records median/Q1/Q3, paired_p99.csv records seed-paired differences and intervals, report.md summarizes coverage and comparisons. Raw records and stdout/stderr stay in the experiment folder. Missing forecast data stays empty. The percentile bootstrap uses resampled matched seed differences and the median with 2000 draws. With one seed the interval is empty. Metadata and native evidence must accompany performance claims.

## Stage B profiles

`ablation` (420 cells) repeats the proposal section 18 component comparisons over 5 seeds: fixed-calibrated, jaco-x, and jaco-x with each of no-prediction, no-uncertainty, no-notify, no-migration, no-hysteresis. The analyzer compares every `jaco-x-*` variant with `jaco-x`.

`contention` (270 cells) runs static-pipe/socket/shm, fixed-calibrated, camo and jaco-x with no, CPU and memory contention (`variant@none`, `variant@cpu`, `variant@memory`). The analyzer compares each loaded variant with the same variant without load, and camo/jaco-x with fixed-calibrated under each load.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\verify_m18.ps1 -ProfileName ablation
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\verify_m18.ps1 -ProfileName contention
```

