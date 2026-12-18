# Stage C1: RQ5 (demo vs conventional mechanisms) and performance-regression tests.
# Run from a PowerShell window that has the Visual Studio x64 tools loaded:
#   powershell -ExecutionPolicy Bypass -File .\scripts\verify_stage_c1.ps1
# Optional full RQ5 measurement (about 10-20 minutes, run it when the laptop is idle):
#   powershell -ExecutionPolicy Bypass -File .\scripts\verify_stage_c1.ps1 -Full
param([switch]$Full)
$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    $build = 'build'
    New-Item -ItemType Directory -Path logs -Force | Out-Null
    $focusedLog = Join-Path (Get-Location) 'logs/StageC1-focused.log'
    $fullLog = Join-Path (Get-Location) 'logs/StageC1-full.log'
    cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release
    if ($LASTEXITCODE -ne 0) { throw 'Configure failed' }
    cmake --build $build --parallel 2
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
    $listed = (ctest --test-dir $build -N | Select-String 'Total Tests:\s+(\d+)').Matches[0].Groups[1].Value
    Write-Host "Registered CTest tests: $listed (expected 242)"
    if ($listed -ne '242') { throw "Unexpected test count $listed" }
    ctest --test-dir $build -L stagec1 --no-tests=error --output-on-failure --output-log $focusedLog
    if ($LASTEXITCODE -ne 0) { throw 'Focused Stage C1 test failure' }
    ctest --test-dir $build --no-tests=error --output-on-failure --output-log $fullLog
    if ($LASTEXITCODE -ne 0) { throw 'Full regression failure' }

    # Short real RQ5 run: 8 variants x 1 seed x 20000 log lines (plus warm-ups).
    $stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
    $out = ".\results\raw\StageC1-demo-smoke-$stamp"
    python .\scripts\run_demo_comparison.py --demo ".\$build\kernivex_demo.exe" --repeats 1 --lines 20000 --output $out
    if ($LASTEXITCODE -ne 0) { throw 'Demo comparison smoke run failed' }
    if ($Full) {
        $out = ".\results\curated\RQ5-demo-$stamp"
        python .\scripts\run_demo_comparison.py --demo ".\$build\kernivex_demo.exe" --repeats 5 --lines 200000 --output $out
        if ($LASTEXITCODE -ne 0) { throw 'Full demo comparison failed' }
    }
    Write-Host "Stage C1 logs: $focusedLog, $fullLog"
} finally { Pop-Location }
