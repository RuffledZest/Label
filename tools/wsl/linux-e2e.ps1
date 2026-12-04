<#
.SYNOPSIS
Runs Label's Linux build and tests in WSL without running Windows out of memory.

.DESCRIPTION
Waits until enough memory is free, boots WSL with a memory cap and runs linux-e2e-job.sh (sync the
WSL clone to a branch, build, unit tests, e2e suite). While that runs it watches Windows' free
memory. When memory gets low it pauses instead of letting anything crash: the e2e tests stop after
the current suite (a build stops at once; it carries on where it was), then WSL shuts down, which
gives all its memory back. Once enough memory has been free for a while it boots WSL again and
carries on. Nothing is lost: finished suites are kept, and every log is in the state folder on the
Windows side (WSL's /tmp doesn't survive a restart).

It only ever shuts down a WSL it booted itself. If WSL is already running, it waits until WSL is
off: something else is using it, and a running VM can't be given a memory cap. Services the
distro starts on boot that the tests don't need (-StopServices) are stopped. .wslconfig gets the
cap only while WSL boots and is put back straight after, also if an earlier run died at that moment.
If this script is killed, the job notices within ~90 s (the heartbeat stops) and shuts WSL down.

  pwsh -File tools/wsl/linux-e2e.ps1 -Branch pc/linux-e2e

Progress: <State>\status.json (rewritten every few seconds) and <State>\runner.log. Test output:
<State>\job.log. Result: <State>\result.txt. A new commit on the branch starts the tests afresh.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Branch,
    [string] $State = (Join-Path $env:LOCALAPPDATA "Label-dev\linux-e2e"),
    [string] $Distro = "Ubuntu-24.04",
    [int] $WslMemoryMB = 4096,
    # Pause when free memory stays under this for PauseAfterSec; stop at once under StopBelowMB.
    [int] $PauseBelowMB = 1500,
    [int] $PauseAfterSec = 15,
    [int] $StopBelowMB = 800,
    # Start or carry on once this much has been free for ResumeAfterSec. 0: enough for the VM to take
    # its whole cap and still stay above the pause level, with 1 GB to spare.
    [int] $ResumeAboveMB = 0,
    [int] $ResumeAfterSec = 180,
    # How long a pause waits for the running suite to finish before stopping it.
    [int] $PauseGraceSec = 600,
    [int] $MaxStarts = 30,
    [string] $StopServices = "docker.socket docker.service containerd.service",
    # Tests of this script: read "free memory" from this file instead of Windows.
    [string] $FakeFreeMBFile = ""
)
$ErrorActionPreference = "Stop"
if ($ResumeAboveMB -le 0) { $ResumeAboveMB = $PauseBelowMB + $WslMemoryMB + 1024 }
$repo = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$jobDir = $PSScriptRoot
$wslConfig = Join-Path $env:USERPROFILE ".wslconfig"
$configBackup = Join-Path $State "wslconfig.backup.json"
$env:WSL_UTF8 = "1"   # wsl.exe prints UTF-16 otherwise

function Write-Log([string] $message) {
    $line = "$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')  $message"
    Add-Content -Path (Join-Path $State "runner.log") -Value $line
    Write-Host $line
}

function Get-FreeMB {
    if ($FakeFreeMBFile) { return [int](Get-Content $FakeFreeMBFile -Raw).Trim() }
    [int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1KB)
}

function Test-WslRunning { [bool](((wsl.exe --list --running --quiet) -join "").Trim()) }

# The job rewrites these files while this reads them: an empty file (Get-Content gives $null) or one
# held open for writing must read as "" rather than end the runner (it did, 2 Dec 2026).
function Read-StateFile([string] $name) {
    $p = Join-Path $State $name
    try { "$(Get-Content $p -Raw -ErrorAction Stop)".Trim() } catch { "" }
}

$script:beat = 0
$script:pauses = 0
# The job in WSL reads these files while we write them, and Windows refuses a write to a file another
# process has open: try a few times, then skip this one. A missed beat is harmless (the job waits
# 90 s); a write error ended the whole run on 4 Dec, which the job then took for a dead runner.
function Write-StateFile([string] $name, [string] $value) {
    for ($i = 0; $i -lt 5; $i++) {
        try { Set-Content -Path (Join-Path $State $name) -Value $value -ErrorAction Stop; return }
        catch { Start-Sleep -Milliseconds 200 }
    }
}
# One line of JSON for whoever watches the run, and the heartbeat the job checks.
function Set-Status([string] $phase, [string] $detail, [int] $free) {
    $script:beat++
    Write-StateFile "heartbeat" $script:beat
    $status = [ordered]@{
        phase = $phase; detail = $detail; freeMB = $free; needMB = $ResumeAboveMB
        stage = Read-StateFile "stage.txt"; suite = Read-StateFile "e2e\current.txt"
        suitesDone = @(Get-ChildItem (Join-Path $State "e2e\suites") -ErrorAction SilentlyContinue).Count
        pauses = $script:pauses; branch = $Branch; updated = (Get-Date -Format "yyyy-MM-dd HH:mm:ss")
    }
    Write-StateFile "status.json" ($status | ConvertTo-Json -Compress)
}

# .wslconfig with the cap: memory and swap set in [wsl2] (added if missing), everything else kept.
function Add-WslCap([string] $text, [int] $memoryMB) {
    $out = [System.Collections.Generic.List[string]]::new()
    $section = ""; $added = $false
    foreach ($line in ($text -split "`r?`n")) {
        if ($line -match '^\s*\[(.+)\]\s*$') {
            $section = $Matches[1].Trim().ToLowerInvariant()
            $out.Add($line)
            if ($section -eq "wsl2" -and -not $added) { $out.Add("memory=${memoryMB}MB"); $out.Add("swap=0"); $added = $true }
            continue
        }
        if ($section -eq "wsl2" -and $line -match '^\s*(memory|swap)\s*=') { continue }
        $out.Add($line)
    }
    if (-not $added) { $out.InsertRange(0, [string[]]@("[wsl2]", "memory=${memoryMB}MB", "swap=0")) }
    ($out -join "`r`n").TrimEnd() + "`r`n"
}

function Restore-WslConfig {
    if (-not (Test-Path $configBackup)) { return }
    $saved = Get-Content $configBackup -Raw | ConvertFrom-Json
    if ($saved.existed) { [IO.File]::WriteAllText($wslConfig, $saved.text) }
    elseif (Test-Path $wslConfig) { Remove-Item $wslConfig }
    Remove-Item $configBackup
}

function Start-CappedWsl {
    Restore-WslConfig
    $existed = Test-Path $wslConfig
    $text = if ($existed) { [IO.File]::ReadAllText($wslConfig) } else { "" }
    @{ existed = $existed; text = $text } | ConvertTo-Json | Set-Content $configBackup
    try {
        [IO.File]::WriteAllText($wslConfig, (Add-WslCap $text $WslMemoryMB))
        $free = wsl.exe -d $Distro -- free -m   # boots the VM, which reads .wslconfig now
    }
    finally { Restore-WslConfig }
    if ($StopServices) { wsl.exe -d $Distro -u root -- systemctl stop $StopServices.Split(" ") 2>$null | Out-Null }
    $totalMB = [int]((@($free) -match '^Mem:') -split '\s+')[1]
    if ($totalMB -gt $WslMemoryMB + 256) {
        wsl.exe --shutdown
        throw "WSL booted with $totalMB MB, not the $WslMemoryMB MB cap: stopped it."
    }
    Write-Log "WSL booted with $totalMB MB (cap $WslMemoryMB MB); stopped: $StopServices"
}

function Stop-Wsl([string] $why) {
    Write-Log "Shutting WSL down: $why"
    wsl.exe --shutdown
}

function Wait-ForMemory {
    $since = $null
    while ($true) {
        $free = Get-FreeMB
        if (Test-WslRunning) {
            $since = $null
            Set-Status "waiting" "WSL is running and this runner didn't start it; waiting until it's off" $free
        }
        elseif ($free -ge $ResumeAboveMB) {
            if (-not $since) { $since = Get-Date }
            $held = [int]((Get-Date) - $since).TotalSeconds
            if ($held -ge $ResumeAfterSec) { return }
            Set-Status "waiting" "$free MB free, enough; starting once it has held for $ResumeAfterSec s ($held s so far)" $free
        }
        else {
            $since = $null
            Set-Status "waiting" "$free MB free; needs $ResumeAboveMB MB" $free
        }
        Start-Sleep -Seconds 5
    }
}

# Runs the job once. Returns its exit code: 0 passed, 1 failures, 2 couldn't run, other: cut off.
function Invoke-Job {
    foreach ($f in "job-exit.txt", "pause") { Remove-Item (Join-Path $State $f) -ErrorAction SilentlyContinue }
    $env:LABEL_JOB_REPO = $repo; $env:LABEL_JOB_STATE = $State; $env:LABEL_JOB_BRANCH = $Branch
    $env:WSLENV = "LABEL_JOB_REPO/p:LABEL_JOB_STATE/p:LABEL_JOB_BRANCH:LABEL_WSL_CLONE"
    $p = Start-Process wsl.exe -ArgumentList "-d $Distro --cd `"$jobDir`" -- bash linux-e2e-job.sh" -WindowStyle Hidden -PassThru
    $lowSince = $null; $pausedAt = $null
    while (-not $p.HasExited) {
        $free = Get-FreeMB
        $stage = Read-StateFile "stage.txt"
        if ($free -lt $StopBelowMB) {
            Stop-Wsl "only $free MB free (critical), stopping at once"
            break
        }
        if ($free -lt $PauseBelowMB) { if (-not $lowSince) { $lowSince = Get-Date } } else { $lowSince = $null }
        if (-not $pausedAt -and $lowSince -and ((Get-Date) - $lowSince).TotalSeconds -ge $PauseAfterSec) {
            if ($stage -eq "e2e") {
                New-Item (Join-Path $State "pause") -ItemType File -Force | Out-Null
                $pausedAt = Get-Date
                Write-Log "Low memory ($free MB free): pausing after the running suite ($(Read-StateFile 'e2e\current.txt'))"
            }
            else {
                Stop-Wsl "low memory ($free MB free) during '$stage'; it carries on from here next time"
                break
            }
        }
        if ($pausedAt -and ((Get-Date) - $pausedAt).TotalSeconds -ge $PauseGraceSec) {
            Stop-Wsl "the running suite didn't finish within $PauseGraceSec s of the pause; it runs again next time"
            break
        }
        Set-Status ($(if ($pausedAt) { "pausing" } else { "running" })) "$free MB free" $free
        Start-Sleep -Seconds 5
    }
    $p.WaitForExit(60000) | Out-Null
    $code = Read-StateFile "job-exit.txt"
    if ($code -eq "") { return -1 }
    [int]$code
}

function Invoke-Runner {
    New-Item $State -ItemType Directory -Force | Out-Null
    Restore-WslConfig   # an earlier run may have died while WSL was booting
    Write-Log "Runner started for $Branch (repo $repo). Pause under $PauseBelowMB MB, stop under $StopBelowMB MB, start/resume above $ResumeAboveMB MB."
    if (Test-WslRunning) { Write-Log "WSL is already running (not started by this runner): waiting until it's off." }
    $starts = 0
    while ($true) {
        Wait-ForMemory
        if (++$starts -gt $MaxStarts) {
            Set-Status "failed" "gave up after $MaxStarts starts" (Get-FreeMB)
            Write-Log "Gave up after $MaxStarts starts."
            exit 2
        }
        Write-Log "Start $starts ($(Get-FreeMB) MB free)."
        Set-Status "booting" "booting WSL with a $WslMemoryMB MB cap" (Get-FreeMB)
        Start-CappedWsl
        $code = Invoke-Job
        if (Test-WslRunning) { Stop-Wsl "the job ended (exit $code); giving its memory back" }
        if ($code -eq 0 -or $code -eq 1) {
            $result = @((Read-StateFile "e2e\result.txt"), (Read-StateFile "unit.txt")) -join "`n"
            Set-Content (Join-Path $State "result.txt") $result
            Set-Status "done" ($(if ($code -eq 0) { "all passed" } else { "finished with failures" })) (Get-FreeMB)
            Write-Log "Finished (exit $code):`n$result"
            exit $code
        }
        if ($code -eq 2) {
            Set-Status "failed" "the job couldn't run; see job.log" (Get-FreeMB)
            Write-Log "The job couldn't run (exit 2). Last lines of job.log:`n$((Get-Content (Join-Path $State 'job.log') -Tail 15) -join "`n")"
            exit 2
        }
        $script:pauses++
        Write-Log "Paused (exit $code). Waiting for memory to carry on."
    }
}

# Dot-sourcing (tests) only defines the functions.
if ($MyInvocation.InvocationName -ne ".") { Invoke-Runner }
