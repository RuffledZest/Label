# Brings a small window of its own to the front, then Label, and presses Space, as Alt+Tab and the space
# bar do. The key is only pressed while Label is the window in front, so it can't land in another program.
# Prints "pressed", or what stopped it. Usage: powershell -File switch-to-label.ps1
Add-Type -AssemblyName System.Windows.Forms
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class LabelFront {
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern void keybd_event(byte key, byte scan, uint flags, UIntPtr extra);
}
"@
$labels = @(Get-Process Label -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 })
if ($labels.Count -ne 1) { "expected one Label window, found $($labels.Count)"; exit }
$label = $labels[0].MainWindowHandle

function Wait-Front($window) {
    for ($i = 0; $i -lt 30; $i++) {
        [System.Windows.Forms.Application]::DoEvents()
        if ([LabelFront]::GetForegroundWindow() -eq $window) { return $true }
        Start-Sleep -Milliseconds 100
    }
    return $false
}

$other = New-Object System.Windows.Forms.Form
$other.Text = "Another program"
$other.Show()
try {
    # Windows only lets a program that had the last key press choose the window in front: a tap of a key
    # that means nothing (not Alt, which would open a window's menu, and the menu takes the space bar).
    [LabelFront]::keybd_event(0xFF, 0, 0, [UIntPtr]::Zero); [LabelFront]::keybd_event(0xFF, 0, 2, [UIntPtr]::Zero)
    [LabelFront]::SetForegroundWindow($other.Handle) | Out-Null
    if (-not (Wait-Front $other.Handle)) { "the other window didn't come to the front"; exit }
    [LabelFront]::SetForegroundWindow($label) | Out-Null
    if (-not (Wait-Front $label)) { "Label didn't come to the front"; exit }
    Start-Sleep -Milliseconds 400
    if ([LabelFront]::GetForegroundWindow() -ne $label) { "Label lost the front"; exit }
    [LabelFront]::keybd_event(0x20, 0x39, 0, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds 40
    [LabelFront]::keybd_event(0x20, 0x39, 2, [UIntPtr]::Zero)
    "pressed"
}
finally { $other.Close() }
