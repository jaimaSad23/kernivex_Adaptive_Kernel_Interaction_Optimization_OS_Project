# Stage C2: dashboard experiment controls (FR-20) and pandas/Matplotlib figures.
# Run from a PowerShell window that has the Visual Studio x64 tools loaded AND the project venv active:
#   powershell -ExecutionPolicy Bypass -File .\scripts\verify_stage_c2.ps1
$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    if (-not $env:VIRTUAL_ENV) { Write-Warning 'No Python virtual environment is active. Activate it first: .\.venv\Scripts\Activate.ps1' }
    python -m pip install -r requirements.txt
    if ($LASTEXITCODE -ne 0) { throw 'Installing requirements.txt failed' }
    $build = 'build'
    New-Item -ItemType Directory -Path logs -Force | Out-Null
    $focusedLog = Join-Path (Get-Location) 'logs/StageC2-focused.log'
    $fullLog = Join-Path (Get-Location) 'logs/StageC2-full.log'
    # Make CMake use the same Python that just received the packages.
    $py = (python -c "import sys; print(sys.executable)").Trim()
    cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DPython3_EXECUTABLE=$py"
    if ($LASTEXITCODE -ne 0) { throw 'Configure failed' }
    cmake --build $build --parallel 2
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
    $listed = (ctest --test-dir $build -N | Select-String 'Total Tests:\s+(\d+)').Matches[0].Groups[1].Value
    Write-Host "Registered CTest tests: $listed (expected 244)"
    if ($listed -ne '244') { throw "Unexpected test count $listed" }
    ctest --test-dir $build -L stagec2 --no-tests=error --output-on-failure --output-log $focusedLog
    if ($LASTEXITCODE -ne 0) { throw 'Focused Stage C2 test failure (is the venv active and requirements installed?)' }
    ctest --test-dir $build --no-tests=error --output-on-failure --output-log $fullLog
    if ($LASTEXITCODE -ne 0) { throw 'Full regression failure' }

    # Draw figures from the newest real analysis that has a summary.json.
    $curated = Get-ChildItem .\results\curated -Directory -ErrorAction SilentlyContinue |
        Where-Object { Test-Path (Join-Path $_.FullName 'summary.json') } | Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if ($curated) {
        python .\scripts\plot_results.py --input $curated.FullName
        if ($LASTEXITCODE -ne 0) { throw 'Plot generation failed' }
        Write-Host "Open the figures in: $($curated.FullName)\plots"
    } else { Write-Warning 'No curated results found, so no figures were drawn.' }
    Write-Host "Stage C2 logs: $focusedLog, $fullLog"
} finally { Pop-Location }
