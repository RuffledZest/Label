# Launches the app, closes it like the X button does (WM_CLOSE), and samples the
# window area until it is gone. Only pixels owned by the app's windows count.
param([string]$Exe)

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class W3 {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern IntPtr WindowFromPoint(POINT p);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, System.Text.StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  public static string Owner(int x, int y) {
    var p = new POINT(); p.X = x; p.Y = y; var h = WindowFromPoint(p); uint pid; GetWindowThreadProcessId(h, out pid);
    var sb = new System.Text.StringBuilder(256); GetClassName(h, sb, 256); return pid + "|" + sb;
  }
}
"@
[W3]::SetProcessDPIAware() | Out-Null

$p = Start-Process $Exe -PassThru
Start-Sleep -Seconds 4
$p.Refresh()
$h = $p.MainWindowHandle
$r = New-Object W3+RECT
[W3]::GetWindowRect($h, [ref]$r) | Out-Null
$x = $r.L + [int](($r.R - $r.L) * 0.25); $y = $r.T + [int](($r.B - $r.T) * 0.6)
$webPids = @(Get-CimInstance Win32_Process -Filter "Name='msedgewebview2.exe'" | Where-Object { $_.ParentProcessId -eq $p.Id -or (Get-CimInstance Win32_Process -Filter "ProcessId=$($_.ParentProcessId)").ParentProcessId -eq $p.Id } | ForEach-Object { $_.ProcessId })
$ours = @($p.Id) + $webPids

$bmp = New-Object System.Drawing.Bitmap 1, 1
$g = [System.Drawing.Graphics]::FromImage($bmp)
[W3]::PostMessage($h, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null   # WM_CLOSE
$sw = [Diagnostics.Stopwatch]::StartNew()
$rows = @()
while ($sw.ElapsedMilliseconds -lt 2000) {
  $o = [W3]::Owner($x, $y)
  $ownerPid = [int]($o.Split('|')[0])
  if ($ours -notcontains $ownerPid) { continue }
  $g.CopyFromScreen($x, $y, 0, 0, $bmp.Size)
  $c = $bmp.GetPixel(0, 0)
  $rows += [pscustomobject]@{ t = $sw.ElapsedMilliseconds; c = ('{0:X2}{1:X2}{2:X2}' -f $c.R, $c.G, $c.B); l = ($c.R + $c.G + $c.B) / 3; w = $o }
}
$bright = @($rows | Where-Object { $_.l -gt 128 })
"own-window samples after close: $($rows.Count)  bright: $($bright.Count)"
$bright | Select-Object -First 5 | ForEach-Object { "{0,5} ms  {1}  {2}" -f $_.t, $_.c, $_.w }
Get-Process -Id $p.Id -ErrorAction SilentlyContinue | Stop-Process
