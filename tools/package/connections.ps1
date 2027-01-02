<#
What a program connects to when nobody asks it to: starts it, watches it and everything it starts, and
lists each TCP connection that leaves this computer. Label must make none (PRIVACY.md).

  pwsh -File tools/package/connections.ps1 -App <Label.exe> [-Seconds 90]

Exit code: 0 none, 1 some (listed). It sees TCP only, sampled five times a second. Not while someone is
using Label. WebView2 settings in this shell's environment are taken out first, to see the app's own.
#>
param([Parameter(Mandatory)][string]$App, [int]$Seconds = 90)
$ErrorActionPreference = "Stop"
$name = [IO.Path]::GetFileNameWithoutExtension($App)
if (Get-Process $name -ErrorAction SilentlyContinue) { throw "$name is running." }
Remove-Item Env:\WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS -ErrorAction SilentlyContinue

$running = Start-Process $App -PassThru
$names = @{ $running.Id = $name }
$seen = [ordered]@{}
try {
    $end = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $end) {
        if ($running.HasExited) { throw "$name ended by itself with $($running.ExitCode)." }
        # What it started, and what those started.
        $all = Get-CimInstance Win32_Process -Property ProcessId, ParentProcessId, Name
        do {
            $before = $names.Count
            foreach ($q in $all) {
                if ($names.ContainsKey([int]$q.ParentProcessId) -and -not $names.ContainsKey([int]$q.ProcessId)) { $names[[int]$q.ProcessId] = $q.Name }
            }
        } while ($names.Count -ne $before)

        foreach ($c in Get-NetTCPConnection -ErrorAction SilentlyContinue) {
            if (-not $names.ContainsKey([int]$c.OwningProcess)) { continue }
            if ($c.RemoteAddress -in "0.0.0.0", "::", "::1" -or $c.RemoteAddress -like "127.*") { continue }
            $seen["$($names[[int]$c.OwningProcess]) -> $($c.RemoteAddress):$($c.RemotePort)"] = $true
        }
        Start-Sleep -Milliseconds 200
    }
} finally {
    if (-not $running.HasExited) { $running.CloseMainWindow() | Out-Null }
    if (-not $running.WaitForExit(20000)) { $running.Kill($true) }
}
if (-not ($names.Values -match "webview")) { throw "No WebView was seen: did the window open?" }
Write-Host "   $($names.Count) processes watched for $Seconds s, $($seen.Count) connections"
$seen.Keys | ForEach-Object { Write-Host "   $_" }
exit [int]($seen.Count -gt 0)
