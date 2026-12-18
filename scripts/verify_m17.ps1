# Run in the x64 Developer PowerShell. Preserve the existing laptop calibration.
$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    $build = 'build-m09'
    $calibration = '.\benchmarks\calibration\default.json'
    if (!(Test-Path $calibration -PathType Leaf)) { throw "M15 calibration file missing: $calibration" }
    New-Item -ItemType Directory -Path logs -Force | Out-Null
    $focusedLog = Join-Path (Get-Location) "logs/M17-focused.log"
    $fullLog = Join-Path (Get-Location) "logs/M17-full.log"
    cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release
    if ($LASTEXITCODE -ne 0) { throw 'Configure failed' }
    cmake --build $build --parallel 2
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
    $bench = ".\$build\kernivex_bench.exe"
    $version = & $bench --version
    Write-Host $version
    if ($LASTEXITCODE -ne 0 -or $version -notmatch '0\.17\.0 \(milestone M17') { throw 'Unexpected executable version' }
    ctest --test-dir $build -L m17 --no-tests=error --output-on-failure --output-log $focusedLog
    if ($LASTEXITCODE -ne 0) { throw 'M17 test failure' }
    ctest --test-dir $build --no-tests=error --output-on-failure --output-log $fullLog
    if ($LASTEXITCODE -ne 0) { throw 'Regression test failure' }
    $digest = $null
    foreach ($variant in 'none','no-notify','no-uncertainty') {
        $raw = & $bench --mode jaco-x --transport shm --workload alternating --seed 1 --messages 120000 --size 256 --deadline-us 5000 --batch 16 --max-wait-us 500 --calibration $calibration --ablation $variant --json
        if ($LASTEXITCODE -ne 0) { throw "Benchmark failed ($variant): $raw" }
        $raw | Set-Content -Encoding UTF8 ".\logs\M17-bench-$variant.json"
        $r = $raw | ConvertFrom-Json
        $j = $r.joint_policy
        if ($r.status -ne 'ok' -or !$r.integrity.checksum_ok -or $r.integrity.received -ne 120000 -or $r.integrity.gaps -ne 0 -or $r.integrity.reorders -ne 0 -or $r.integrity.duplicates -ne 0 -or !$r.forecast.ready -or $j.ablation -ne $variant -or $j.candidate_evaluations -le 0 -or $j.uncertainty_enabled -ne ($variant -ne 'no-uncertainty')) { throw "Benchmark checks failed ($variant)" }
        if ($variant -eq 'no-notify' -and $r.migration.transport_end -eq 'shm' -and $j.final_notify -ne 'per-batch') { throw 'Notification control failed' }
        if ($digest -and $digest -ne $r.integrity.checksum) { throw 'Benchmark checksums differ' }
        $digest = $r.integrity.checksum
        [pscustomobject]@{Workload='alternating'; Variant=$variant; Received=$r.integrity.received; P99_us=$r.latency_us.p99; Misses=$r.deadline_misses; Migrations=$r.migration.count; Candidates=$j.candidate_evaluations; Notify=$j.final_notify; Checksum=$digest} | Format-List
    }
    # Reuse exactly the same deterministic bytes for both file runs.
    $fixture = Join-Path ([System.IO.Path]::GetTempPath()) ("kernivex-m17-" + [guid]::NewGuid() + ".log")
    try {
        $writer = [IO.StreamWriter]::new($fixture,$false,[Text.UTF8Encoding]::new($false))
        try {
            $chunk = (1..1000 | ForEach-Object { "INFO status=200 latency_us=150 request=$_`n" }) -join ''
            for ($i=0; $i -lt 500; $i++) { $writer.Write($chunk) }
        } finally { $writer.Dispose() }
        $fileDigest = $null
        foreach ($variant in 'none','no-depth') {
            $raw = & ".\$build\kernivex_demo.exe" --input $fixture --mode jaco-x --transport shm --file-backend iocp --queue-depth 8 --ablation $variant --calibration $calibration --json
            if ($LASTEXITCODE -ne 0) { throw "File demo failed ($variant): $raw" }
            $raw | Set-Content -Encoding UTF8 ".\logs\M17-file-$variant.json"
            $r = $raw | ConvertFrom-Json
            if (!$r.checksum_ok -or !$r.summary_match -or $r.lines -ne 500000 -or $r.file_io.bytes -ne (Get-Item $fixture).Length -or $r.file_io.largest_group -lt 1 -or $r.file_io.largest_group -gt 8) { throw "File integrity/depth check failed ($variant)" }
            if ($variant -eq 'no-depth' -and $r.file_io.largest_group -ne 1) { throw 'Depth ablation did not keep depth one' }
            if ($fileDigest -and $fileDigest -ne $r.checksum) { throw 'File checksums differ' }
            $fileDigest = $r.checksum
            [pscustomobject]@{Workload='file'; Variant=$variant; Lines=$r.lines; LargestGroup=$r.file_io.largest_group; Candidates=$r.joint_policy.candidate_evaluations; ForecastReady=$r.forecast.ready; Checksum=$fileDigest} | Format-List
        }
    } finally { if (Test-Path $fixture) { Remove-Item -LiteralPath $fixture } }
} finally { Pop-Location }
