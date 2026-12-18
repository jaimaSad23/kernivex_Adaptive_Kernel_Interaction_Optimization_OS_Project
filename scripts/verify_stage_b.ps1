# Gap-closing Stage B: contention workloads, ablations A1/A5/A6, decision-overhead metric.
# Run from a PowerShell window that has the Visual Studio x64 tools loaded:
#   powershell -ExecutionPolicy Bypass -File .\scripts\verify_stage_b.ps1
$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    $build = 'build'
    New-Item -ItemType Directory -Path logs -Force | Out-Null
    $focusedLog = Join-Path (Get-Location) 'logs/StageB-focused.log'
    $fullLog = Join-Path (Get-Location) 'logs/StageB-full.log'
    cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release
    if ($LASTEXITCODE -ne 0) { throw 'Configure failed' }
    cmake --build $build --parallel 2
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
    $listed = (ctest --test-dir $build -N | Select-String 'Total Tests:\s+(\d+)').Matches[0].Groups[1].Value
    Write-Host "Registered CTest tests: $listed (expected 239)"
    if ($listed -ne '239') { throw "Unexpected test count $listed" }
    ctest --test-dir $build -L stageb --no-tests=error --output-on-failure --output-log $focusedLog
    if ($LASTEXITCODE -ne 0) { throw 'Focused Stage B test failure' }
    ctest --test-dir $build --no-tests=error --output-on-failure --output-log $fullLog
    if ($LASTEXITCODE -ne 0) { throw 'Full regression failure' }

    # Short demonstration that contention is real: the same run under none / cpu / memory load.
    $bench = ".\$build\kernivex_bench.exe"
    $rows = foreach ($load in 'none','cpu','memory') {
        $raw = & $bench --mode fixed --transport pipe --batch 16 --max-wait-us 500 --workload steady --messages 60000 --size 256 --contention $load --json
        if ($LASTEXITCODE -ne 0) { throw "contention $load run failed: $raw" }
        $r = $raw | ConvertFrom-Json
        if ($r.status -ne 'ok' -or !$r.integrity.checksum_ok -or $r.integrity.received -ne 60000 -or $r.contention.kind -ne $load) { throw "$load integrity/config check failed" }
        [pscustomobject]@{Contention=$load; HelperThreads=$r.contention.helper_threads; P99_us=$r.latency_us.p99; Throughput=[math]::Round($r.throughput_msgs_per_s); ProducerCpu_ms=$r.cpu_ms.producer}
    }
    $rows | Format-Table -AutoSize | Out-String | Write-Host
    $rows | Format-Table -AutoSize | Out-String | Set-Content -Encoding UTF8 (Join-Path (Get-Location) 'logs/StageB-contention-demo.txt')
    Write-Host "Stage B logs: $focusedLog, $fullLog and logs\StageB-contention-demo.txt"
} finally { Pop-Location }
