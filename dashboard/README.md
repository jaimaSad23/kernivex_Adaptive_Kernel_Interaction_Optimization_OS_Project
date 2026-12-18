# M20 results dashboard

From the project root with the existing Python venv active:
```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\verify_m20.ps1
```
The script installs the existing declared Flask dependency if missing, runs read-only endpoint tests, checks for the completed standard experiment, and starts the dashboard at http://127.0.0.1:5000. Open the address in a browser. Ctrl+C stops the server. If port 5000 is in use, pass -Port 5001.

The dashboard reads M18 curated summary.json files under results/curated. Default selection prefers a complete standard dataset. Filter workload, payload and metric. Bar length is the median, white whiskers are the interquartile range (Q1–Q3); the paired table shows the provided seed-paired bootstrap intervals. These describe the observed experiments. They do not establish a general performance advantage. M19 access-denied result is recorded in the UI. No benchmark is launched and no raw ETL or arbitrary file is served.

The test fixtures contain synthetic values only inside temporary directories. The live UI uses the laptop's native curated results. The original M18 benchmark binary remains unchanged.
