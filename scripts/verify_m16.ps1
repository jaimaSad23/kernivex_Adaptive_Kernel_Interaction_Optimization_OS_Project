# Run in the x64 Developer PowerShell. Preserve the existing laptop calibration.
$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    $build = 'build-m09'
    $calibration = '.\benchmarks\calibration\default.json'
    if (!(Test-Path $calibration -PathType Leaf)) { throw "M15 calibration file missing: $calibration" }
    New-Item -ItemType Directory -Path logs -Force | Out-Null
    $focusedLog = Join-Path (Get-Location) "logs/M16-focused.log"
    $fullLog = Join-Path (Get-Location) "logs/M16-full.log"
    cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release
    if ($LASTEXITCODE -ne 0) { throw 'Configure failed' }
    cmake --build $build --parallel 2
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
    $bench = ".\$build\kernivex_bench.exe"
    $version = & $bench --version
    Write-Host $version
    if ($LASTEXITCODE -ne 0 -or $version -notmatch '0\.16\.0 \(milestone M16') { throw 'Unexpected executable version' }
    ctest --test-dir $build -L m16 --no-tests=error --output-on-failure --output-log $focusedLog
    if ($LASTEXITCODE -ne 0) { throw 'M16 test failure' }
    ctest --test-dir $build --no-tests=error --output-on-failure --output-log $fullLog
    if ($LASTEXITCODE -ne 0) { throw 'Regression test failure' }
    $digest = $null
    foreach ($mode in 'independent','jaco','predictive') {
        $raw = & $bench --mode $mode --transport pipe --workload alternating --seed 1 --messages 120000 --size 256 --deadline-us 5000 --batch 16 --max-wait-us 500 --calibration $calibration --json
        if ($LASTEXITCODE -ne 0) { throw "$mode failed: $raw" }
        $raw | Set-Content -Encoding UTF8 ".\logs\M16-$mode.json"
        $r = $raw | ConvertFrom-Json
        if ($r.status -ne 'ok' -or !$r.integrity.checksum_ok -or $r.integrity.received -ne 120000 -or
            $r.integrity.gaps -ne 0 -or $r.integrity.reorders -ne 0 -or $r.integrity.duplicates -ne 0 -or
            $r.config.mode -ne $mode -or !$r.forecast.ready) { throw "$mode integrity/config/forecast check failed" }
        if ($digest -and $digest -ne $r.integrity.checksum) { throw "$mode cross-run checksum mismatch" }
        $digest = $r.integrity.checksum
        if ($mode -ne 'independent' -and ($r.joint_policy.candidate_evaluations -le 0 -or $r.joint_policy.correction_samples -le 0)) { throw "$mode did not exercise the joint controller" }
        [pscustomobject]@{Mode=$mode; Received=$r.integrity.received; P99_us=$r.latency_us.p99; Misses=$r.deadline_misses; Migrations=$r.migration.count; Candidates=$r.joint_policy.candidate_evaluations; Changes=$r.joint_policy.changes; Checksum=$digest} | Format-List
    }
} finally { Pop-Location }
