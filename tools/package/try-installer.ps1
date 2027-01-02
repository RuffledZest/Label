<#
Tries the installer as a new user would get it: installs Label for this user without a word, starts the
installed one until its window has loaded, uninstalls it and looks for what was left behind.

  pwsh -File tools/package/try-installer.ps1      # after tools/package/windows-installer.ps1

For a machine nobody uses Label on (GitHub's): it refuses when Label is installed or running.
#>
$ErrorActionPreference = "Stop"
$repo = (Resolve-Path "$PSScriptRoot\..\..").Path
$product = Get-Content "$repo\product.json" -Raw | ConvertFrom-Json
$name = $product.name
$setup = "$repo\build\package\$name-$($product.version)-Windows-Setup.exe"
$app = "$env:LOCALAPPDATA\Programs\$name"
$plugins = "$env:LOCALAPPDATA\Programs\Common"
$vst3 = "$plugins\VST3\$name Vocal.vst3"
$clap = "$plugins\CLAP\$name Vocal"
$log = "$repo\build\package\try-installer.log"

function Step($text) { Write-Host "== $text" }

if (-not (Test-Path $setup)) { throw "No installer at ${setup}: run tools/package/windows-installer.ps1 first." }
if (Get-Process $name -ErrorAction SilentlyContinue) { throw "$name is running." }
foreach ($p in $app, $vst3, $clap) { if (Test-Path $p) { throw "$p is there already: this would replace or remove it." } }

# The download is what its .sha256 says.
$said = ((Get-Content "$setup.sha256" -Raw).Trim() -split "\s+")[0]
if ($said -ne (Get-FileHash $setup -Algorithm SHA256).Hash.ToLower()) { throw "The .sha256 file doesn't match the installer." }

Step "Installing"
$p = Start-Process $setup "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /CURRENTUSER /LOG=`"$log`"" -PassThru -Wait
if ($p.ExitCode) { Get-Content $log -Tail 40; throw "The installer ended with $($p.ExitCode)." }
foreach ($f in "$app\$name.exe", "$app\unins000.exe", "$vst3\Contents\x86_64-win\$name Vocal.vst3", "$clap\$name Vocal.clap") {
    if (-not (Test-Path $f)) { throw "Not installed: $f" }
}
$version = (Get-Item "$app\$name.exe").VersionInfo.ProductVersion
if ($version -ne $product.version) { throw "The installed $name says it is $version, not $($product.version)." }

try {
    Step "Starting the installed $name"
    $env:WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS = "--remote-debugging-port=9339"
    $running = Start-Process "$app\$name.exe" -PassThru
    $title = $null
    for ($i = 0; $i -lt 90 -and -not $title; $i++) {
        Start-Sleep 1
        if ($running.HasExited) { throw "$name ended by itself with $($running.ExitCode)." }
        try {
            $page = Invoke-RestMethod "http://127.0.0.1:9339/json" -TimeoutSec 2 | Where-Object { $_.type -eq "page" -and $_.url -ne "about:blank" } | Select-Object -First 1
            $title = $page.title
        } catch {}
    }
    if (-not $title) { throw "$name's window didn't load within 90 seconds." }
    Start-Sleep 5
    if ($running.HasExited) { throw "$name ended soon after its window loaded." }
    Write-Host "   its window loaded: $title"

    # Every library it uses comes from its own folder, Windows, or WebView2: not from a build tool on this machine.
    $foreign = $running.Modules.FileName | Where-Object { $_ -notlike "$app\*" -and $_ -notlike "$env:WINDIR\*" -and $_ -notmatch "\\EdgeWebView\\" }
    if ($foreign) { $foreign | ForEach-Object { Write-Host "   from elsewhere: $_" }; throw "The installed $name uses libraries it didn't bring." }

    $running.CloseMainWindow() | Out-Null
    if (-not $running.WaitForExit(20000)) { throw "$name didn't close." }

    Step "Left alone, it connects to nothing (PRIVACY.md)"
    pwsh -NoProfile -File "$PSScriptRoot\connections.ps1" -App "$app\$name.exe"
    if ($LASTEXITCODE) { throw "$name connected to something by itself." }
} finally {
    if ($running -and -not $running.HasExited) { $running.Kill($true) }
    Remove-Item Env:\WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS -ErrorAction SilentlyContinue

    Step "Uninstalling"
    Start-Process "$app\unins000.exe" "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART" -Wait
    for ($i = 0; $i -lt 30 -and (Test-Path $app); $i++) { Start-Sleep 1 } # it finishes in a copy of itself
}
$left = $app, $vst3, $clap | Where-Object { Test-Path $_ }
if ($left) { throw "Left behind: $($left -join ', ')" }
Step "Done: installs, starts, closes and uninstalls"
