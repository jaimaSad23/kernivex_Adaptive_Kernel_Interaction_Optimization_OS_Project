param(
    [ValidateSet('smoke','standard','full','ablation','contention')][string]$ProfileName='smoke',
    [string]$PowerMode='unrecorded',
    [switch]$Resume,
    [switch]$RetryInterrupted
)
$ErrorActionPreference='Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    if (!(Test-Path '.\benchmarks\calibration\default.runs.jsonl')) { throw 'Missing M15 calibration evidence (default.runs.jsonl)' }
    $build='build-m09'
    $bench=".\$build\kernivex_bench.exe"
    $raw=".\results\raw\M18-$ProfileName"
    if (!$Resume) {
        if (Test-Path $raw) { throw "Experiment directory exists. Use -Resume to continue the same experiment: $raw" }
        cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release
        if ($LASTEXITCODE -ne 0) { throw 'Configuration failed' }
        cmake --build $build --parallel 2
        if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
        foreach ($label in 'focused','full') {
            $ctArgs=@('--test-dir',$build,'--output-on-failure','--no-tests=error')
            if ($label -eq 'focused') { $ctArgs+=@('-L','m18') }
            New-Item -ItemType Directory -Force logs | Out-Null
            $log=Join-Path (Get-Location) "logs/M18-$label.log"
            ctest @ctArgs --output-log $log
            if ($LASTEXITCODE -ne 0) { throw "CTest $label failed" }
        }
    }
    $version=& $bench --version
    Write-Host $version
    if ($LASTEXITCODE -ne 0 -or $version -notmatch '0\.18\.0 \(milestone M18') { throw 'Unexpected benchmark binary' }
    $runArgs=@('--profile',$ProfileName,'--bench',$bench,'--output',$raw,'--power-mode',$PowerMode)
    if ($Resume) { $runArgs+='--resume' }
    if ($RetryInterrupted) { $runArgs+='--retry-interrupted' }
    python .\scripts\run_benchmarks.py @runArgs
    if ($LASTEXITCODE -ne 0) { throw "Benchmark runner stopped. Inspect $raw for the failed/interrupted cell." }
    $stamp=Get-Date -Format 'yyyyMMdd-HHmmss-fff'
    $curated=".\results\curated\M18-$ProfileName-$stamp"
    python .\scripts\analyze_results.py --input $raw --output $curated
    if ($LASTEXITCODE -ne 0) { throw 'Analyzer detected incomplete or inconsistent evidence' }
    Get-Content "$curated\report.md" -TotalCount 18
    Write-Host "Curated evidence: $curated"
} finally { Pop-Location }
