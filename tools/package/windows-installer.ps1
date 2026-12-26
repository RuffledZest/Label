<#
Builds Label's Windows installer: stages the Release build's files, adds Microsoft's C++ runtime and
the licences, checks that every program and library finds what it needs, and runs Inno Setup.

  pwsh -File tools/package/windows-installer.ps1            # build Release first, then package
  pwsh -File tools/package/windows-installer.ps1 -SkipBuild # package what's already built

Needs: Visual Studio 2022 Build Tools (the C++ runtime and dumpbin come from there) and Inno Setup 6
(`winget install JRSoftware.InnoSetup`). Output: build/package/<Name>-<version>-Windows-Setup.exe
and its .sha256. The plugin is included when the build has it (-DLABEL_BUILD_PLUGIN=ON).
#>
param([switch] $SkipBuild)

$ErrorActionPreference = "Stop"
$repo = (Resolve-Path "$PSScriptRoot\..\..").Path
$product = Get-Content "$repo\product.json" -Raw | ConvertFrom-Json
$name = $product.name
$version = $product.version
$build = "$repo\build\windows"
$out = "$repo\build\package"
$stage = "$out\stage"

function Step($text) { Write-Host "== $text" }

# ---- Tools -------------------------------------------------------------------------------------
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -property installationPath
# Version-named folders only (there's also a "v143" one).
$redist = Get-ChildItem "$vs\VC\Redist\MSVC" -Directory | Where-Object { $_.Name -match '^\d+(\.\d+)+$' -and (Test-Path "$($_.FullName)\vc_redist.x64.exe") } |
          Sort-Object { [version]$_.Name } | Select-Object -Last 1
$crt = Get-ChildItem "$($redist.FullName)\x64" -Directory -Filter "Microsoft.VC*.CRT" | Select-Object -First 1
$dumpbin = Get-ChildItem "$vs\VC\Tools\MSVC" -Recurse -Filter dumpbin.exe | Where-Object { $_.FullName -match "Hostx64\\x64" } | Select-Object -First 1
$iscc = @("$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe", "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe") |
        Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $redist -or -not $crt) { throw "Microsoft's C++ runtime (VC\Redist) wasn't found in $vs." }
if (-not $dumpbin) { throw "dumpbin.exe wasn't found in $vs." }
if (-not $iscc) { throw "Inno Setup 6 isn't installed: winget install JRSoftware.InnoSetup" }

# ---- Build ---------------------------------------------------------------------------------------
if (-not $SkipBuild) {
    Step "Building Release (memory-safe: one project at a time)"
    # Quoted: PowerShell would read -m:1 as one of its own parameters.
    & cmake --build --preset windows-release -- '-m:1' '-p:CL_MPCount=3'
    if ($LASTEXITCODE) { throw "The Release build failed." }
}

$appDir = "$build\engine\LabelApp_artefacts\Release"
$pluginDir = "$build\engine\LabelVocal_artefacts\Release"
foreach ($f in "$name.exe", "LabelPluginHost.exe", "LabelVoiceHost.exe", "LabelMCP.exe", "onnxruntime.dll", "libmp3lame.dll") {
    if (-not (Test-Path "$appDir\$f")) { throw "$f is missing from ${appDir}: build the windows-release preset first." }
}

# ---- Stage ---------------------------------------------------------------------------------------
Step "Staging files in $stage"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force "$stage\app", "$stage\redist" | Out-Null
$skip = @("*.pdb", "*.map", "*.lib", "*.exp", "*.ilk")

# Label and its helpers, their libraries and licences.
# (-Exclude only works on a path ending in \*: without it nothing was copied.)
Get-ChildItem "$appDir\*" -File -Exclude $skip | Copy-Item -Destination "$stage\app"
# Microsoft's C++ runtime next to the programs (app-local; Microsoft allows redistributing these).
$crtFiles = Get-ChildItem $crt.FullName -Filter *.dll
$crtFiles | Copy-Item -Destination "$stage\app"
# Label's own documents.
Copy-Item "$repo\LICENSE" "$stage\app\LICENSE.txt"
foreach ($doc in "README.md", "PRIVACY.md", "CHANGELOG.md", "THIRD_PARTY.md") { Copy-Item "$repo\$doc" "$stage\app\$doc" }

# The plugin, if built: VST3 bundle, and the CLAP in its own folder (its voice helper and ONNX
# Runtime sit beside it, and CLAP hosts look in subfolders).
$hasPlugin = Test-Path "$pluginDir\VST3\$name Vocal.vst3"
if ($hasPlugin) {
    $vst3 = "$stage\plugin\VST3"
    New-Item -ItemType Directory -Force $vst3 | Out-Null
    Copy-Item "$pluginDir\VST3\$name Vocal.vst3" $vst3 -Recurse
    Get-ChildItem $vst3 -Recurse -Include $skip | Remove-Item -Force
    $vst3Bin = "$vst3\$name Vocal.vst3\Contents\x86_64-win"
    $crtFiles | Copy-Item -Destination $vst3Bin

    $clap = "$stage\plugin\CLAP\$name Vocal"
    New-Item -ItemType Directory -Force $clap | Out-Null
    Get-ChildItem "$pluginDir\CLAP\*" -File -Exclude $skip | Copy-Item -Destination $clap
    $crtFiles | Copy-Item -Destination $clap

    Copy-Item "$($redist.FullName)\vc_redist.x64.exe" "$stage\redist"
} else {
    Write-Host "   (no Label Vocal plugin in this build: the installer won't offer it)"
}

# What must be there, so a copy that silently picks up nothing fails here, not on a user's PC.
$must = @("app\$name.exe", "app\LabelPluginHost.exe", "app\LabelVoiceHost.exe", "app\LabelMCP.exe", "app\onnxruntime.dll",
          "app\libmp3lame.dll", "app\vcruntime140.dll", "app\LICENSE.txt", "app\PRIVACY.md")
if ($hasPlugin) {
    $must += @("plugin\VST3\$name Vocal.vst3\Contents\x86_64-win\$name Vocal.vst3", "plugin\VST3\$name Vocal.vst3\Contents\x86_64-win\LabelVoiceHost.exe",
               "plugin\CLAP\$name Vocal\$name Vocal.clap", "plugin\CLAP\$name Vocal\LabelVoiceHost.exe", "plugin\CLAP\$name Vocal\onnxruntime.dll")
}
$absent = $must | Where-Object { -not (Test-Path "$stage\$_") }
if ($absent) { $absent | ForEach-Object { Write-Host "   NOT STAGED: $_" }; throw "Some files didn't make it into the installer (above)." }

# ---- Check every program and library finds its DLLs -------------------------------------------------
# A DLL must be beside it, part of Windows (System32), or the C++ runtime we ship. Catches a library
# the build forgot to copy before a user does.
Step "Checking each program's DLLs"
$system = "$env:WINDIR\System32"
$problems = @()
foreach ($bin in Get-ChildItem $stage -Recurse -Include *.exe, *.dll, *.clap, *.vst3 -File | Where-Object { $_.FullName -notmatch "\\redist\\" }) {
    $deps = & $dumpbin.FullName /nologo /dependents $bin.FullName | Where-Object { $_ -match "^\s+\S+\.dll\s*$" } | ForEach-Object { $_.Trim() }
    foreach ($dll in $deps) {
        $local = Test-Path (Join-Path $bin.DirectoryName $dll)
        $found = $local -or (Test-Path (Join-Path $system $dll)) -or ($dll -match "^(api-ms-win|ext-ms-win)-")
        if (-not $found) { $problems += "$($bin.FullName.Substring($stage.Length + 1)) needs $dll" }
        # System32 on a build PC also holds DLLs that Visual Studio or the C++ redistributable put
        # there; a clean PC hasn't got them. Those must be staged next to the program instead.
        elseif (-not $local -and (Get-Item (Join-Path $system $dll) -ErrorAction SilentlyContinue).VersionInfo.ProductName -match "Visual Studio|Visual C\+\+") {
            $problems += "$($bin.FullName.Substring($stage.Length + 1)) needs $dll from Visual Studio's runtime (not part of Windows): stage it"
        }
    }
}
if ($problems) { $problems | ForEach-Object { Write-Host "   MISSING: $_" }; throw "Some programs wouldn't start on a clean PC (above)." }
Write-Host "   all found"

# ---- Installer -----------------------------------------------------------------------------------
$crtVersion = [version](Get-Item "$($crt.FullName)\vcruntime140.dll").VersionInfo.ProductVersion
Step "Building the installer (Inno Setup; C++ runtime $crtVersion)"
New-Item -ItemType Directory -Force $out | Out-Null
& $iscc /Qp `
    "/DAppName=$name" "/DAppVersion=$version" "/DAppPublisher=$($product.company)" "/DAppURL=$($product.repository)" `
    "/DAppExe=$name.exe" "/DHasPlugin=$([int]$hasPlugin)" "/DStage=$stage" "/DOutputDir=$out" "/DIconFile=$repo\tools\package\windows\label.ico" `
    "/DCrtMajor=$($crtVersion.Major)" "/DCrtMinor=$($crtVersion.Minor)" "/DCrtBuild=$($crtVersion.Build)" `
    "$repo\tools\package\windows\Label.iss"
if ($LASTEXITCODE) { throw "Inno Setup failed." }

$setup = "$out\$name-$version-Windows-Setup.exe"
$hash = (Get-FileHash $setup -Algorithm SHA256).Hash.ToLower()
"$hash  $(Split-Path $setup -Leaf)" | Set-Content "$setup.sha256" -Encoding ascii

# The build's maps stay here, not in the installer: keep them with the release, to read its crash notes
# (tools/package/crash-lookup.mjs).
$maps = "$out\$name-$version-maps.zip"
if (Test-Path $maps) { Remove-Item $maps }
$mapFiles = "$name.map", "LabelPluginHost.map", "LabelVoiceHost.map" | ForEach-Object {
    if (Test-Path "$appDir\$_") { "$appDir\$_" }
    elseif ($f = Get-ChildItem "$build\engine" -Recurse -Filter $_ | Where-Object { $_.FullName -match "\\Release\\" } | Select-Object -First 1) { $f.FullName }
    else { throw "$_ is missing: the Release build writes it beside the program." }
}
Compress-Archive $mapFiles $maps
Write-Host "   keep $maps to read this release's crash notes"

Step "Done: $setup ($([math]::Round((Get-Item $setup).Length / 1MB, 1)) MB)"
Write-Host "   SHA-256 $hash"
