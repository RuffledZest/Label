# Prints True if the running Label process, or one of its plugin helpers (LabelPluginHost, where
# third-party plugins and their windows live), has a visible top-level window with this exact title.
# Usage: powershell -File has-window.ps1 "Label Test Gain"
param([string]$Title)
Add-Type @"
using System; using System.Text; using System.Runtime.InteropServices;
public static class LabelWindows {
    delegate bool Proc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] static extern bool EnumWindows(Proc p, IntPtr l);
    [DllImport("user32.dll")] static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    public static bool Has(uint pid, string title) {
        bool found = false;
        EnumWindows((h, l) => {
            uint p; GetWindowThreadProcessId(h, out p);
            var s = new StringBuilder(256); GetWindowText(h, s, 256);
            if (p == pid && IsWindowVisible(h) && s.ToString() == title) found = true;
            return true;
        }, IntPtr.Zero);
        return found;
    }
}
"@
$found = $false
foreach ($p in @(Get-Process Label, LabelPluginHost -ErrorAction SilentlyContinue)) {
    if ([LabelWindows]::Has([uint32]$p.Id, $Title)) { $found = $true }
}
$found
