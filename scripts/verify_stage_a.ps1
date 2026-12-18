# Gap-closing Stage A (scatter/gather sockets + batched IOCP completion retrieval).
# Run in the x64 Developer PowerShell from the project root:
#   .\scripts\verify_stage_a.ps1
$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    $build = 'build'
    New-Item -ItemType Directory -Path logs -Force | Out-Null
    $focusedLog = Join-Path (Get-Location) 'logs/StageA-focused.log'
    $fullLog = Join-Path (Get-Location) 'logs/StageA-full.log'
    cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release
    if ($LASTEXITCODE -ne 0) { throw 'Configure failed' }
    cmake --build $build --parallel 2
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
    $listed = (ctest --test-dir $build -N | Select-String 'Total Tests:\s+(\d+)').Matches[0].Groups[1].Value
    Write-Host "Registered CTest tests: $listed (expected 225)"
    if ($listed -ne '225') { throw "Unexpected test count $listed" }
    # The three new tests, plus the existing socket/IOCP/file tests that exercise the changed code.
    $focused = 'm03_frame_header_only_matches_encode|m06_socket|m10_'
    ctest --test-dir $build -R $focused --no-tests=error --output-on-failure --output-log $focusedLog
    if ($LASTEXITCODE -ne 0) { throw 'Focused Stage A test failure' }
    ctest --test-dir $build --no-tests=error --output-on-failure --output-log $fullLog
    if ($LASTEXITCODE -ne 0) { throw 'Full regression failure' }
    Write-Host "Stage A logs: $focusedLog and $fullLog"
} finally { Pop-Location }
