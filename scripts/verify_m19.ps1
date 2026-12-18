$ErrorActionPreference='Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    $folder=New-Item -ItemType Directory -Path (Join-Path 'logs' ('M19-'+[guid]::NewGuid().ToString('N')))
    $exe=Join-Path $folder.FullName 'm19_probe.exe'
    $obj=Join-Path $folder.FullName 'm19_probe.obj'
    $etl=Join-Path $folder.FullName 'probe.etl'
    cl.exe /nologo /EHsc /std:c++20 /W4 /O2 /DUNICODE /D_UNICODE "/Fo$obj" "/Fe$exe" .\tools\etw\m19_probe.cpp advapi32.lib
    if ($LASTEXITCODE -ne 0) {throw 'M19 standalone build failed'}
    $raw=& $exe $etl
    $code=$LASTEXITCODE
    $report=Join-Path $folder.FullName 'report.json'
    $raw | Set-Content -Encoding UTF8 $report
    $r=$raw | ConvertFrom-Json
    if ($r.schema -ne 'kernivex.etw.v1') {throw 'Invalid probe output'}
    $r | Format-List
    Write-Host "Evidence: $report"
    if ($code -ne 0) {throw "M19 probe error. Review stage and win32_code. Evidence directory: $folder"}
    if (Test-Path $etl) {Remove-Item -LiteralPath $etl}
} finally {Pop-Location}
