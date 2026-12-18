# M20 results dashboard

From the project root with the existing Python venv active:
```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\verify_m20.ps1
```
The script installs the existing declared Flask dependency if missing, runs read-only endpoint tests, checks for the completed standard experiment, and starts the dashboard at http://127.0.0.1:5000. Open the address in a browser. Ctrl+C stops the server. If port 5000 is in use, pass -Port 5001.

The dashboard reads M18 curated summary.json files under results/curated. Default selection prefers a complete standard dataset. Filter workload, payload and metric. Bar length is the median, white whiskers are the interquartile range (Q1–Q3); the paired table shows the provided seed-paired bootstrap intervals. These describe the observed experiments. They do not establish a general performance advantage. M19 access-denied result is recorded in the UI. No benchmark is launched and no raw ETL or arbitrary file is served.

The test fixtures contain synthetic values only inside temporary directories. The live UI uses the laptop's native curated results. The original M18 benchmark binary remains unchanged.

## Run panel (FR-20, added in Stage C2)

The page now has a **Run an experiment** panel. Pick a program (benchmark or log-processing demo), a policy, a transport and the other listed options, then press **Start run**. The dashboard starts `kernivex_bench.exe` or `kernivex_demo.exe` from this project's `build` folder (or `build-m09`) and shows the P50/P99 latency, throughput, time, migrations and the integrity check for the finished run. The last 10 runs of the session are listed.

Safety rules, all enforced by `dashboard/runner.py` and tested in `dashboard/test_dashboard.py`:
- Only the listed options are accepted. Numbers have fixed ranges (for example 1000 to 200000 messages). Nothing typed in the browser becomes a file name, path or free-text command-line argument, and no shell is used.
- One run at a time; a second request gets "409 a run is already in progress". **Cancel** stops the native program. A run that exceeds 300 seconds is stopped.
- The server listens on 127.0.0.1 only, refuses other Host names, and a start request must be JSON with the header `X-Kernivex-Request: 1` (a web page on another site cannot send it).
- A run started here is a quick live measurement. It is not written to `results/curated` and is not part of the evaluation evidence; use the experiment scripts for that.
- Results are never invented: a native error, a timeout or a failed integrity check is shown as failed.
