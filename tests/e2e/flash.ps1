# Launches the app and samples its window for 3 s, reporting how many frames
# had bright content (white flash) and the title bar colour.
param([string]$Exe)

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class W {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
  [DllImport("user32.dll")] public static extern IntPtr WindowFromPoint(POINT p);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, System.Text.StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  public static string Describe(int x, int y) {
    var p = new POINT(); p.X = x; p.Y = y; var h = WindowFromPoint(p);
    var sb = new System.Text.StringBuilder(256); GetClassName(h, sb, 256); uint pid; GetWindowThreadProcessId(h, out pid);
    return sb.ToString() + " (pid " + pid + ")";
  }
}
"@
[W]::SetProcessDPIAware() | Out-Null

Get-Process Label -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 500
$p = Start-Process $Exe -PassThru
$sw = [Diagnostics.Stopwatch]::StartNew()
$frames = @()
$bmp = New-Object System.Drawing.Bitmap 1, 1
$g = [System.Drawing.Graphics]::FromImage($bmp)

while ($sw.ElapsedMilliseconds -lt 3000) {
  $p.Refresh()
  $h = $p.MainWindowHandle
  if ($h -eq [IntPtr]::Zero) { continue }
  $r = New-Object W+RECT
  [W]::GetWindowRect($h, [ref]$r) | Out-Null
  $pts = @(
    @{ n = 'content'; x = $r.L + [int](($r.R - $r.L) * 0.25); y = $r.T + [int](($r.B - $r.T) * 0.6) },
    @{ n = 'title';   x = $r.L + [int](($r.R - $r.L) * 0.5);  y = $r.T + 12 }
  )
  $row = @{ t = $sw.ElapsedMilliseconds }
  foreach ($pt in $pts) {
    $g.CopyFromScreen($pt.x, $pt.y, 0, 0, $bmp.Size)
    $c = $bmp.GetPixel(0, 0)
    $row[$pt.n] = '{0:X2}{1:X2}{2:X2}' -f $c.R, $c.G, $c.B
    $row[$pt.n + 'L'] = ($c.R + $c.G + $c.B) / 3
  }
  $row['win'] = [W]::Describe($pts[0].x, $pts[0].y)
  $frames += [pscustomobject]$row
}

$bright = @($frames | Where-Object { $_.contentL -gt 128 })
"samples: $($frames.Count)  bright content samples: $($bright.Count)"
if ($bright.Count) { "bright from $($bright[0].t) ms to $($bright[-1].t) ms, colour $($bright[0].content)" }
"app pid: $($p.Id)"
$frames | Where-Object { $_.t -gt 700 -and $_.t -lt 1700 } | ForEach-Object { "{0,5} ms  {1}  {2}" -f $_.t, $_.content, $_.win }
"title bar colour (last sample): $($frames[-1].title)   content colour (last): $($frames[-1].content)"
