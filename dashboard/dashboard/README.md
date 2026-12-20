# KERNIVEX results desk (proposal section 6.10, FR-20)

From the project root, with the Python venv active:
```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\verify_m20.ps1
```
The script runs the dashboard tests, checks that a completed standard result exists, and starts the server at http://127.0.0.1:5000. Open that address in a browser (press Ctrl+F5 once after an update). Ctrl+C stops the server. If port 5000 is busy, add `-Port 5001`.

## What the page shows

The proposal asks the dashboard to present optimization decisions, resource consumption, communication statistics and experimental comparisons, with clear experiment controls. Each is a view in the left-hand pipe:

| View | What it answers | Proposal item |
|---|---|---|
| Overview | For each research question (RQ1 to RQ5): how many workload and payload cells are better, worse or inconclusive | experimental comparisons |
| Run an experiment | Start one benchmark or log-processing run; see latency, CPU, buffer memory, calls per message and controller decisions | experiment controls |
| Policy comparison | Any metric for every policy, by workload and payload size, as bars and a policy by workload heat table | experimental comparisons |
| Paired tests | P99 difference between two policies on the same seeds, with a 95% interval for every cell | experimental comparisons |
| Resources and communication | Latency percentiles, throughput, CPU time, buffer peak, submissions, notifications and Win32 calls per message | resource consumption, communication statistics |
| Optimization decisions | Migrations, rollbacks, pause time, controller time, forecast quality, ablations and system-load runs | optimization decisions |
| Log-processing app | The practical application compared across transports and policies (RQ5) | practical application |
| Platform and evidence | Windows features probed, what could not be measured (ETW), hashes that tie results to one build and calibration | reproducibility |

Pick the result set at the top right. A Stage D2 run folder holds the `standard`, `ablation` and `contention` profiles and `RQ5-demo`; earlier M18 folders are still listed. Every chart has a Table button with the same numbers, tooltips work from the keyboard, and the light and dark themes follow the system setting (the button at the bottom of the left rail overrides it).

## How to read the statistics
- Bars show the median over seeds; whiskers show the middle half (Q1 to Q3).
- A paired cell is "better" or "worse" only when its whole 95% interval lies on one side of zero (or of 1× in the application view). Otherwise it is "inconclusive".
- Lighter tally bars on the overview (RQ1, RQ2) compare point estimates and are not statistical tests.
- Nothing is computed that is not in the summary files, except counting cells and taking medians across workloads.

## Safety rules (enforced in `app.py` and `runner.py`, tested in `test_dashboard.py`)
- Local only: the server listens on 127.0.0.1 and refuses other Host names; start requests need JSON and the header `X-Kernivex-Request: 1`.
- Result names are two safe path segments at most, links are refused, files are size limited, and only the known evidence files are read. `/api/platform` forwards a fixed list of fields; process ids, thread ids and machine or user names never leave the server.
- Run requests use fixed option lists and number ranges, no shell, one run at a time, 300 second limit. A run started here is a live measurement only; it is not written to `results/curated`.
- The page loads no outside script, font or image. Names from result files are inserted as text, never as markup.

## Files
`app.py`, `runner.py`, `test_dashboard.py`, and `static/`: `index.html`, `style.css`, `kx.js` (data and formats), `charts.js` (charts, tooltip, tables), `views_results.js`, `views_live.js`, `boot.js`. Each script runs in its own function scope.
