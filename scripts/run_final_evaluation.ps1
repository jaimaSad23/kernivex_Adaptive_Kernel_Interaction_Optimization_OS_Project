# Stage D2: the FINAL evaluation of KERNIVEX, run once on the finished code.
#
# Run from a Visual Studio x64 Developer prompt, inside PowerShell, with the
# Python venv active. Always start it like this:
#
#   powershell -ExecutionPolicy Bypass -File .\scripts\run_final_evaluation.ps1 -Quick
#   powershell -ExecutionPolicy Bypass -File .\scripts\run_final_evaluation.ps1
#
# -Quick   rehearsal: every step with ONE seed per cell (about 1/5 of the work)
#          and a short demo. Nothing from a quick run goes into results\curated.
#          It also prints how long the real run will take on THIS laptop.
# (none)   the real run: calibrate, standard (720 runs), ablation (420),
#          contention (270), the 5-seed log-processing demo, analysis, plots,
#          and ONE evidence zip to send back.
# -Resume  continue an interrupted run (use the same -Quick or no -Quick).
#          Optional: -Stamp <value> if you want a specific earlier run.
param(
    [switch]$Quick,
    [switch]$Resume,
    [string]$Stamp = '',
    [switch]$SkipConfirm
)
$ErrorActionPreference = 'Stop'
$ExpectedTests = 244

function Step([string]$text) {
    Write-Host ''
    Write-Host ('=== ' + $text + ' ===') -ForegroundColor Cyan
}
function Run-Native([string]$what, [scriptblock]$command) {
    & $command
    if ($LASTEXITCODE -ne 0) { throw ($what + ' failed (exit code ' + $LASTEXITCODE + ')') }
}

Push-Location (Join-Path $PSScriptRoot '..')
try {
    $total = [Diagnostics.Stopwatch]::StartNew()
    if ($Quick) { $tag = 'D2Q' } else { $tag = 'D2' }

    # ---------------------------------------------------------------- checks
    Step 'Checking the tools'
    foreach ($tool in 'cmake', 'ninja', 'cl', 'python') {
        if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
            throw ("'" + $tool + "' was not found. Open the Visual Studio Developer prompt, type powershell, and activate the venv (.venv\Scripts\Activate.ps1).")
        }
    }
    Run-Native 'Python packages (flask, pandas, matplotlib)' { python -c "import flask, pandas, matplotlib" }
    Run-Native 'Calibration self-test' { python .\scripts\calibrate.py --self-test }
    Run-Native 'Packager self-test' { python .\scripts\package_final_evidence.py --self-test }

    $powerMode = 'unrecorded'
    try {
        $line = (powercfg /getactivescheme) | Out-String
        if ($line -match '\(([^)]+)\)') { $powerMode = ($Matches[1] -replace '[^A-Za-z0-9 _-]', '') }
    } catch { }
    Write-Host ('Active power plan: ' + $powerMode)
    $onBattery = $false
    try {
        $battery = Get-CimInstance Win32_Battery -ErrorAction Stop
        if ($battery -and ($battery | Where-Object { $_.BatteryStatus -eq 1 })) { $onBattery = $true }
    } catch { }
    if ($onBattery) {
        Write-Warning 'The laptop is running on battery. Plug it in and run again.'
        if (-not $SkipConfirm) { throw 'Stopped: plug in the charger first (or add -SkipConfirm).' }
    }

    # ------------------------------------------------------------- run folder
    $latestFile = '.\results\raw\' + $tag + '-latest.txt'
    New-Item -ItemType Directory -Force -Path '.\results\raw' | Out-Null
    if ($Resume) {
        if ($Stamp -eq '') {
            if (-not (Test-Path $latestFile)) { throw 'Nothing to resume: no earlier run was recorded.' }
            $Stamp = (Get-Content $latestFile -Raw).Trim()
        }
    } else {
        if ($Stamp -eq '') { $Stamp = Get-Date -Format 'yyyyMMdd-HHmmss' }
        if (Test-Path ('.\results\raw\' + $tag + '-' + $Stamp)) { throw 'This run folder already exists. Use -Resume.' }
    }
    $rawRoot = '.\results\raw\' + $tag + '-' + $Stamp
    if ($Quick) {
        $curRoot = $rawRoot + '\curated'
        $cal = $rawRoot + '\calibration\quick.json'
        $calSeeds = @('1000')
        $demoRepeats = '1'
        $demoLines = '20000'
    } else {
        $curRoot = '.\results\curated\' + $tag + '-' + $Stamp
        $cal = '.\benchmarks\calibration\final.json'
        $calSeeds = @('1000', '1001', '1002')
        $demoRepeats = '5'
        $demoLines = '200000'
    }
    New-Item -ItemType Directory -Force -Path $rawRoot | Out-Null
    New-Item -ItemType Directory -Force -Path $curRoot | Out-Null
    Set-Content -Path $latestFile -Value $Stamp
    Write-Host ('Run id: ' + $Stamp + '   (to continue after an interruption add: -Resume)')

    if (-not $Quick -and -not $Resume -and -not $SkipConfirm) {
        Write-Host ''
        Write-Host 'Before you start, check ALL of these:' -ForegroundColor Yellow
        Write-Host '  1. The charger is plugged in and Windows power mode is Best performance.'
        Write-Host '  2. Every other program is closed (browser, Teams, Discord, music, VS Code).'
        Write-Host '  3. You will not touch the laptop for the next 1.5 to 3 hours.'
        Write-Host '  4. You already ran the -Quick rehearsal successfully.'
        $answer = Read-Host 'Type YES (capital letters) to start'
        if ($answer -ne 'YES') { Write-Host 'Cancelled. Nothing was changed.'; return }
    }

    # ------------------------------------------------------------------ build
    Step 'Building the final code (Release)'
    Run-Native 'Configure' { cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release }
    Run-Native 'Build' { cmake --build build --parallel 2 }
    $benchVersion = (& .\build\kernivex_bench.exe --version | Out-String).Trim()
    if ($LASTEXITCODE -ne 0) { throw 'kernivex_bench.exe --version failed' }
    Write-Host $benchVersion

    if (-not $Quick -and -not $Resume) {
        Step 'Full regression suite on the final code'
        $listed = (ctest --test-dir build -N | Select-String 'Total Tests:\s+(\d+)').Matches[0].Groups[1].Value
        Write-Host ('Registered CTest tests: ' + $listed + ' (expected ' + $ExpectedTests + ')')
        if ($listed -ne [string]$ExpectedTests) { throw ('Unexpected test count ' + $listed) }
        New-Item -ItemType Directory -Force -Path logs | Out-Null
        $fullLog = Join-Path (Get-Location) 'logs\StageD2-full.log'
        ctest --test-dir build --no-tests=error --output-on-failure --output-log $fullLog
        if ($LASTEXITCODE -ne 0) { throw 'The regression suite failed. Do not continue; send me the last 40 lines.' }
    }

    # ------------------------------------------------------------ calibration
    if ($Resume -and (Test-Path $cal)) {
        Step 'Calibration (reusing the table made earlier in this run)'
    } else {
        Step 'Calibrating on the final code (fresh table, final code, old table untouched)'
        New-Item -ItemType Directory -Force -Path (Split-Path $cal) | Out-Null
        $calArgs = @('.\scripts\calibrate.py', '--bench', '.\build\kernivex_bench.exe', '--output', $cal, '--messages', '6000', '--seeds') + $calSeeds
        python @calArgs
        if ($LASTEXITCODE -ne 0) { throw 'Calibration failed' }
    }

    # --------------------------------------------------------------- profiles
    $elapsed = @{}
    foreach ($prof in 'standard', 'ablation', 'contention') {
        $raw = Join-Path $rawRoot $prof
        $cur = Join-Path $curRoot $prof
        if (Test-Path (Join-Path $cur 'summary.json')) {
            Step ($prof + ': already finished, skipping')
            continue
        }
        Step ('Profile ' + $prof)
        $sw = [Diagnostics.Stopwatch]::StartNew()
        $pyArgs = @('.\scripts\run_benchmarks.py', '--profile', $prof, '--bench', '.\build\kernivex_bench.exe',
                    '--calibration', $cal, '--output', $raw, '--power-mode', $powerMode)
        if ($Quick) { $pyArgs += @('--repeats', '1') }
        if (Test-Path $raw) { $pyArgs += @('--resume', '--retry-interrupted') }
        python @pyArgs
        if ($LASTEXITCODE -ne 0) { throw ('Benchmark runner stopped in profile ' + $prof + '. Run the same command again with -Resume added.') }
        if (Test-Path $cur) {
            Move-Item -Path $cur -Destination ($cur + '-incomplete-' + (Get-Date -Format 'HHmmss'))
        }
        python .\scripts\analyze_results.py --input $raw --output $cur
        if ($LASTEXITCODE -ne 0) { throw ('Analysis of ' + $prof + ' found incomplete or inconsistent evidence.') }
        python .\scripts\plot_results.py --input $cur
        if ($LASTEXITCODE -ne 0) { throw ('Plotting ' + $prof + ' failed') }
        $sw.Stop()
        $elapsed[$prof] = $sw.Elapsed.TotalMinutes
        Write-Host ($prof + ' finished in ' + [math]::Round($sw.Elapsed.TotalMinutes, 1) + ' minutes')
    }

    # -------------------------------------------------------------- RQ5 demo
    $demoOut = Join-Path $curRoot 'RQ5-demo'
    if (Test-Path (Join-Path $demoOut 'report.md')) {
        Step 'RQ5 demo comparison: already finished, skipping'
    } else {
        Step 'RQ5: real log-processing demo, 8 mechanisms on the same log'
        if (Test-Path $demoOut) {
            Move-Item -Path $demoOut -Destination ($demoOut + '-incomplete-' + (Get-Date -Format 'HHmmss'))
        }
        $sw = [Diagnostics.Stopwatch]::StartNew()
        python .\scripts\run_demo_comparison.py --demo .\build\kernivex_demo.exe --calibration $cal `
            --repeats $demoRepeats --lines $demoLines --output $demoOut --power-mode $powerMode
        if ($LASTEXITCODE -ne 0) { throw 'Demo comparison failed' }
        $sw.Stop()
        $elapsed['demo'] = $sw.Elapsed.TotalMinutes
    }

    # --------------------------------------------------------------- package
    Step 'Packing the evidence'
    $zip = '.\results\raw\' + $tag + '-evidence-' + $Stamp + '.zip'
    python .\scripts\package_final_evidence.py --curated $curRoot --raw $rawRoot --calibration $cal `
        --output $zip --bench-version $benchVersion
    if ($LASTEXITCODE -ne 0) { throw 'Packaging failed' }

    $total.Stop()
    Write-Host ''
    Write-Host ('Total time this session: ' + [math]::Round($total.Elapsed.TotalMinutes, 1) + ' minutes') -ForegroundColor Green
    if ($Quick) {
        $sum = 0.0
        foreach ($k in 'standard', 'ablation', 'contention') { if ($elapsed.ContainsKey($k)) { $sum += $elapsed[$k] } }
        if ($sum -gt 0) {
            Write-Host ('Rehearsal profiles took ' + [math]::Round($sum, 1) + ' minutes with 1 seed each.')
            Write-Host ('The REAL run (5 seeds) will take about ' + [math]::Round($sum * 5, 0) + ' minutes plus the demo and calibration.') -ForegroundColor Yellow
        }
        Write-Host 'Rehearsal finished. Nothing from it is committed or used in the report.'
        Write-Host 'Now run the real evaluation without -Quick.'
    } else {
        Write-Host ('SEND ME THIS ONE FILE: ' + (Resolve-Path $zip)) -ForegroundColor Green
        Write-Host 'Then commit: results\curated\ and benchmarks\calibration\final.* with the message "Stage D2: final evaluation".'
    }
} finally {
    Pop-Location
}
