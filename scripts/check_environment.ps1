<#
.SYNOPSIS
    KERNIVEX read-only environment check.

.DESCRIPTION
    Reports the toolchain, Windows SDK, Windows build, privilege level and the
    tracing tools that are available - WITHOUT elevating and WITHOUT changing
    anything on the computer. The only file it writes is the report itself:
        logs\environment_check.txt   (the logs folder is git-ignored)

    Run it from the repository root inside the x64 Visual Studio Developer
    PowerShell, so that the compiler and SDK variables are visible:

        powershell -NoProfile -ExecutionPolicy Bypass -File scripts\check_environment.ps1

    "-ExecutionPolicy Bypass" applies only to this one PowerShell process; it
    does not change the computer's execution-policy setting.

    Status words:  OK  |  MISSING  |  WARNING  |  INFO
#>
[CmdletBinding()]
param(
    [string]$ReportPath = "logs\environment_check.txt"
)

$ErrorActionPreference = "Continue"
$script:Lines = New-Object System.Collections.Generic.List[string]

function Write-Report([string]$Text) {
    $script:Lines.Add($Text)
    Write-Output $Text
}

function Write-Item([string]$Status, [string]$Name, [string]$Value) {
    Write-Report ("  [{0,-7}] {1,-34} {2}" -f $Status, $Name, $Value)
}

# Runs a native program and returns its combined output as plain strings plus
# its exit code. Never throws; a missing program returns $null.
function Invoke-Native([string]$Program, [string[]]$Arguments) {
    $command = Get-Command $Program -ErrorAction SilentlyContinue
    if ($null -eq $command) { return $null }
    $output = & $command.Source @Arguments 2>&1 | ForEach-Object { $_.ToString() }
    return [pscustomobject]@{ Path = $command.Source; Output = @($output); ExitCode = $LASTEXITCODE }
}

function First-Line($Result, [string]$Pattern) {
    if ($null -eq $Result) { return $null }
    foreach ($line in $Result.Output) {
        if ([string]::IsNullOrWhiteSpace($line)) { continue }
        if ($Pattern -eq "" -or $line -match $Pattern) { return $line.Trim() }
    }
    return $null
}

$now = Get-Date -Format "yyyy-MM-dd HH:mm:ss zzz"
Write-Report "KERNIVEX environment check (read-only, no elevation)"
Write-Report "Generated: $now"
Write-Report "Folder   : $((Get-Location).Path)"
Write-Report ""

# ---------------------------------------------------------------------------
Write-Report "1. Session and privileges"
Write-Item "INFO" "PowerShell version" $PSVersionTable.PSVersion.ToString()
$identity  = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = New-Object Security.Principal.WindowsPrincipal($identity)
$elevated  = $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
Write-Item "INFO" "User" $identity.Name
if ($elevated) {
    Write-Item "WARNING" "Running elevated (administrator)" "yes - KERNIVEX must work WITHOUT admin; please rerun in a normal shell"
} else {
    Write-Item "OK" "Running elevated (administrator)" "no (correct for normal KERNIVEX use)"
}
$groups = Invoke-Native "whoami.exe" @("/groups")
if ($null -ne $groups) {
    $plu = ($groups.Output -join "`n") -match "S-1-5-32-559"
    $status = "INFO"
    $text = "no (ETW session control expected to be denied without admin)"
    if ($plu) { $text = "yes (user-mode ETW session control may be permitted)" }
    Write-Item $status "Performance Log Users member" $text
} else {
    Write-Item "MISSING" "whoami.exe" "not found; group membership unknown"
}
Write-Report ""

# ---------------------------------------------------------------------------
Write-Report "2. Windows"
$cv = "HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion"
$build = (Get-ItemProperty -Path $cv -Name CurrentBuildNumber -ErrorAction SilentlyContinue).CurrentBuildNumber
$ubr   = (Get-ItemProperty -Path $cv -Name UBR -ErrorAction SilentlyContinue).UBR
$disp  = (Get-ItemProperty -Path $cv -Name DisplayVersion -ErrorAction SilentlyContinue).DisplayVersion
$os    = Get-CimInstance Win32_OperatingSystem -ErrorAction SilentlyContinue
if ($os) { Write-Item "INFO" "Edition" $os.Caption }
Write-Item "INFO" "Build" "$build.$ubr ($disp)"
if ([int]$build -ge 22000) {
    Write-Item "OK" "Build >= 22000 (I/O ring API level)" "yes - the API should exist; the probe checks it for real"
} else {
    Write-Item "WARNING" "Build >= 22000 (I/O ring API level)" "no - I/O rings expected to be unavailable"
}
Write-Item "INFO" "Processor architecture" $env:PROCESSOR_ARCHITECTURE
if ($os) {
    $ramGiB = [math]::Round(($os.TotalVisibleMemorySize * 1KB) / 1GB, 1)
    Write-Item "INFO" "Physical memory" "$ramGiB GiB"
}
Write-Report ""

# ---------------------------------------------------------------------------
Write-Report "3. Visual Studio developer shell"
$vsVer   = $env:VSCMD_VER
$tgtArch = $env:VSCMD_ARG_TGT_ARCH
$hostArch = $env:VSCMD_ARG_HOST_ARCH
if ($vsVer) { Write-Item "OK" "Developer shell version" $vsVer } else { Write-Item "MISSING" "Developer shell" "VSCMD_VER not set - open the x64 Developer PowerShell first" }
if ($tgtArch -eq "x64") {
    Write-Item "OK" "Target architecture" "x64"
} elseif ($tgtArch) {
    Write-Item "WARNING" "Target architecture" "$tgtArch - must be x64 (Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64)"
} else {
    Write-Item "MISSING" "Target architecture" "unknown (not a developer shell)"
}
if ($hostArch) { Write-Item "INFO" "Host architecture" $hostArch }
if ($env:VCToolsVersion) { Write-Item "OK" "MSVC toolset (VCToolsVersion)" $env:VCToolsVersion }
Write-Report ""

# ---------------------------------------------------------------------------
Write-Report "4. Compiler and build tools"
$cl = Invoke-Native "cl.exe" @()
if ($null -ne $cl) {
    $banner = First-Line $cl "Compiler Version"
    $status = "OK"
    if ($banner -notmatch "for x64") { $status = "WARNING" }
    Write-Item $status "cl.exe" "$banner"
    Write-Item "INFO" "cl.exe path" $cl.Path
} else {
    Write-Item "MISSING" "cl.exe" "not on PATH - open the x64 Developer PowerShell"
}
foreach ($tool in @(
        @{ Name = "cmake.exe"; Args = @("--version"); Pattern = "cmake version" },
        @{ Name = "ninja.exe"; Args = @("--version"); Pattern = "" },
        @{ Name = "py.exe";    Args = @("--version"); Pattern = "Python" },
        @{ Name = "python.exe"; Args = @("--version"); Pattern = "Python" },
        @{ Name = "git.exe";   Args = @("--version"); Pattern = "git version" })) {
    $result = Invoke-Native $tool.Name $tool.Args
    if ($null -ne $result) {
        Write-Item "OK" $tool.Name ("{0}   [{1}]" -f (First-Line $result $tool.Pattern), $result.Path)
    } elseif ($tool.Name -eq "git.exe") {
        Write-Item "INFO" "git.exe" "not on PATH (fine: GitHub Desktop has its own Git)"
    } else {
        Write-Item "MISSING" $tool.Name "not found on PATH"
    }
}
$venvPython = Join-Path (Get-Location).Path ".venv\Scripts\python.exe"
if (Test-Path $venvPython) {
    $venv = & $venvPython --version 2>&1 | ForEach-Object { $_.ToString() }
    Write-Item "OK" ".venv Python (decision D4)" "$venv"
} else {
    Write-Item "INFO" ".venv Python (decision D4)" "not created yet (needed from the dashboard milestone)"
}
Write-Report ""

# ---------------------------------------------------------------------------
Write-Report "5. Windows SDK (headers and import libraries)"
$sdkDir = $env:WindowsSdkDir
$sdkVer = $env:WindowsSDKVersion
if ($sdkVer) { $sdkVer = $sdkVer.TrimEnd('\') }
if ($sdkDir -and $sdkVer) {
    Write-Item "OK" "WindowsSDKVersion" $sdkVer
    Write-Item "INFO" "WindowsSdkDir" $sdkDir
    # Headers can live in several SDK include folders; search all of them
    # (the first version of this script looked in only one folder per header).
    $includeRoot = Join-Path $sdkDir "Include\$sdkVer"
    $includeFolders = @("um", "shared", "winrt", "ucrt", "cppwinrt")
    $lib = Join-Path $sdkDir "Lib\$sdkVer\um\x64"
    foreach ($header in @("windows.h", "winsock2.h", "ioringapi.h", "ntioring_x.h", "evntrace.h", "sdkddkver.h")) {
        $found = $null
        foreach ($folder in $includeFolders) {
            $candidate = Join-Path (Join-Path $includeRoot $folder) $header
            if (Test-Path $candidate) { $found = $candidate; break }
        }
        if ($found) {
            Write-Item "OK" $header $found
        } else {
            Write-Item "MISSING" $header ("not found in Include\$sdkVer\{" + ($includeFolders -join ",") + "}")
        }
    }
    foreach ($item in @(
            @{ Name = "kernel32.lib (x64)"; Path = (Join-Path $lib "kernel32.lib") },
            @{ Name = "ws2_32.lib (x64)";   Path = (Join-Path $lib "ws2_32.lib") },
            @{ Name = "advapi32.lib (x64)"; Path = (Join-Path $lib "advapi32.lib") })) {
        if (Test-Path $item.Path) {
            Write-Item "OK" $item.Name $item.Path
        } else {
            Write-Item "MISSING" $item.Name $item.Path
        }
    }
} else {
    Write-Item "MISSING" "Windows SDK variables" "WindowsSdkDir/WindowsSDKVersion not set - open the x64 Developer PowerShell"
}
Write-Report ""

# ---------------------------------------------------------------------------
Write-Report "6. Tracing tools (checked without elevation; nothing is started)"
foreach ($tool in @("logman.exe", "tracerpt.exe", "wpr.exe", "xperf.exe", "wpa.exe")) {
    $command = Get-Command $tool -ErrorAction SilentlyContinue
    if ($command) {
        Write-Item "OK" $tool $command.Source
    } else {
        $note = "not found"
        if ($tool -eq "xperf.exe" -or $tool -eq "wpa.exe") { $note = "not found (part of the optional Windows Performance Toolkit)" }
        Write-Item "MISSING" $tool $note
    }
}
# Read-only query of running trace sessions. Without admin rights this may be
# refused; the exit code and message are recorded as evidence either way.
$sessions = Invoke-Native "logman.exe" @("query", "-ets")
if ($null -ne $sessions) {
    $status = "INFO"
    $summary = "exit code $($sessions.ExitCode)"
    $joined = ($sessions.Output -join " ")
    if ($sessions.ExitCode -eq 0) {
        $summary += " - listing allowed without elevation (raw output below)"
    } elseif ($joined -match "Access is denied|denied") {
        $summary += " - access denied without elevation (expected for a normal account)"
    } else {
        $summary += " - " + (First-Line $sessions "")
    }
    Write-Item $status "logman query -ets (read-only)" $summary
    # Keep the first lines of the raw output as evidence (the session list's
    # wording depends on the Windows display language, so it is not parsed).
    $shown = 0
    foreach ($line in $sessions.Output) {
        if ([string]::IsNullOrWhiteSpace($line)) { continue }
        Write-Report ("      | " + $line.TrimEnd())
        $shown++
        if ($shown -ge 15) { Write-Report "      | ..."; break }
    }
}
Write-Report ""

# ---------------------------------------------------------------------------
Write-Report "7. Standalone probe executable"
$probe = Join-Path (Get-Location).Path "build-probe\capability_probe.exe"
if (Test-Path $probe) {
    Write-Item "OK" "build-probe\capability_probe.exe" "built (run it separately; see the instructions)"
} else {
    Write-Item "INFO" "build-probe\capability_probe.exe" "not built yet"
}
Write-Report ""
Write-Report "End of environment check."

# ---------------------------------------------------------------------------
$folder = Split-Path -Parent $ReportPath
if ($folder -and -not (Test-Path $folder)) {
    New-Item -ItemType Directory -Path $folder -Force | Out-Null
}
$script:Lines | Out-File -FilePath $ReportPath -Encoding utf8
Write-Output ""
Write-Output "Report saved to $ReportPath"
