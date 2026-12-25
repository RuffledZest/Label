# Films Label's whole window while it closes (WM_CLOSE, as the X button sends) or is ended by force,
# and prints how much of it was white in the worst frame. A black window sits right behind Label, so
# what's on the desktop never counts. Needs a real screen; Label must not be running.
param([Parameter(Mandatory)][string]$Exe, [ValidateSet('close', 'kill')][string]$How = 'close', [string]$Picture)

Add-Type -AssemblyName System.Drawing, System.Windows.Forms
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class W3 {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int w, int g, uint flags);
}
"@
[W3]::SetProcessDPIAware() | Out-Null

$p = Start-Process $Exe -PassThru
for ($i = 0; $i -lt 300; $i++) { $p.Refresh(); if ($p.MainWindowHandle -ne 0) { break }; Start-Sleep -Milliseconds 100 }
$h = $p.MainWindowHandle
if ($h -eq 0) { "no window"; exit 2 }
Start-Sleep -Seconds 6 # the page is up

$r = New-Object W3+RECT
[W3]::GetWindowRect($h, [ref]$r) | Out-Null
$behind = New-Object Windows.Forms.Form
$behind.FormBorderStyle = 'None'; $behind.BackColor = 'Black'; $behind.StartPosition = 'Manual'; $behind.ShowInTaskbar = $false
$behind.SetBounds($r.L - 20, $r.T - 20, $r.R - $r.L + 40, $r.B - $r.T + 40)
$behind.Show()
foreach ($window in $behind.Handle, $h) { [W3]::SetWindowPos($window, [IntPtr](-1), 0, 0, 0, 0, 0x13) | Out-Null } # topmost, Label above
$settle = [Diagnostics.Stopwatch]::StartNew()
while ($settle.ElapsedMilliseconds -lt 800) { [Windows.Forms.Application]::DoEvents(); Start-Sleep -Milliseconds 20 }

$w = $r.R - $r.L - 20; $tall = $r.B - $r.T - 20
function Get-White {
  $b = New-Object Drawing.Bitmap $w, $tall
  $g = [Drawing.Graphics]::FromImage($b)
  $g.CopyFromScreen($r.L + 10, $r.T + 10, 0, 0, $b.Size)
  $g.Dispose()
  $white = 0; $lit = 0; $all = 0
  for ($y = 20; $y -lt $tall; $y += [int]($tall / 24)) {
    for ($x = 5; $x -lt $w; $x += [int]($w / 36)) {
      $c = $b.GetPixel($x, $y); $level = ($c.R + $c.G + $c.B) / 3
      $all++; if ($level -gt 100) { $white++ }; if ($level -gt 4) { $lit++ }
    }
  }
  [pscustomobject]@{ White = [int](100 * $white / $all); Lit = [int](100 * $lit / $all); Bitmap = $b }
}

$before = Get-White
$before.Bitmap.Dispose()
if ($How -eq 'close') { [W3]::PostMessage($h, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null }
else { Start-Process taskkill -ArgumentList '/F', '/PID', $p.Id -WindowStyle Hidden }
$sw = [Diagnostics.Stopwatch]::StartNew()
$worst = 0; $frames = 0; $gone = $false
while ($sw.ElapsedMilliseconds -lt 3000) {
  $shot = Get-White
  if ($shot.Lit -eq 0) { $gone = $true; $shot.Bitmap.Dispose(); break }
  $frames++
  if ($shot.White -gt $worst) { $worst = $shot.White; if ($Picture) { $shot.Bitmap.Save($Picture) } }
  $shot.Bitmap.Dispose()
  [Windows.Forms.Application]::DoEvents()
}
$behind.Close()
if (!$p.WaitForExit(5000)) { Stop-Process -Id $p.Id -Force }
"before=$($before.White) worst=$worst frames=$frames shown=$($before.Lit -gt 50) gone=$gone"
