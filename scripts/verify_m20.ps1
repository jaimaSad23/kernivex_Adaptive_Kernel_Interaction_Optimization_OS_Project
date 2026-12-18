param([int]$Port=5000)
$ErrorActionPreference='Stop'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    python -m pip show Flask | Out-Null
    if ($LASTEXITCODE -ne 0) {
        python -m pip install -r requirements.txt
        if ($LASTEXITCODE -ne 0) { throw 'Flask installation failed' }
    }
    python .\dashboard\test_dashboard.py
    if ($LASTEXITCODE -ne 0) { throw 'Dashboard tests failed' }
    $summary=Get-ChildItem .\results\curated -Directory | Where-Object {Test-Path (Join-Path $_.FullName 'summary.json')} | Where-Object {
        $s=Get-Content (Join-Path $_.FullName 'summary.json') -Raw | ConvertFrom-Json
        $s.schema -eq 'kernivex.analysis.v1' -and $s.profile -eq 'standard' -and $s.complete -and $s.accepted -eq 720
    } | Select-Object -First 1
    if (!$summary) {throw 'Completed M18 standard summary missing'}
    Write-Host "M18 evidence: $($summary.FullName)"
    Write-Host "Open http://127.0.0.1:$Port in your browser. Ctrl+C stops only the dashboard."
    python .\dashboard\app.py --port $Port
} finally {Pop-Location}
