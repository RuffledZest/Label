# Builds ONNX Runtime 1.32.0 from source for Label's voice helper, with telemetry compiled out
# (Vocal Pro step 8, docs/plan-vocal-pro.md), and packs what Label needs into one folder:
#
#   include/              the C and C++ API headers (as in Microsoft's NuGet package)
#   lib/onnxruntime.dll   the library, and lib/onnxruntime.lib to link it
#   LICENSE, ThirdPartyNotices.txt
#   BUILD-INFO.txt        the source commit, the build flags, the compiler, the date
#   SHA256SUMS.txt        a hash per file
#
# Then configure Label with it:  cmake --preset windows -DLABEL_ORT_BUILD=<that folder>
# (cmake/onnxruntime/CMakeLists.txt; without it, Label uses Microsoft's NuGet package).
#
# Needs: Visual Studio 2022 (C++), CMake, Python 3, Git, about 15 GB of disk and an hour or more.
# The source is fetched once (a shallow clone of the v1.32.0 tag) and checked against the commit
# the NuGet package's DLL says it was built from. ONNX Runtime fetches its own dependencies while
# configuring (abseil, protobuf, onnx, ...), pinned by hash in its cmake/deps.txt.
#
# Usage: pwsh -File tools/onnx/build-onnxruntime-windows.ps1 [-Work <folder>] [-Out <folder>] [-Parallel 2]
#   -Parallel N runs up to N projects with N compilers each (N*N at once): 2 suits a 16 GB PC.

param(
    [string]$Work = "$env:LOCALAPPDATA\Label-dev\ort",
    [string]$Out = "$env:LOCALAPPDATA\Label-dev\onnxruntime-1.32.0-label",
    [int]$Parallel = 2
)

$ErrorActionPreference = 'Stop'
$version = '1.32.0'
$commit = 'fab30a46491a40f5e4c968b80e8a59acbbb91b53'   # v1.32.0, as its DLL in NuGet names it
$repository = 'https://github.com/microsoft/onnxruntime.git'

# ---- Source -------------------------------------------------------------------------------------
if (-not (Test-Path "$Work\.git")) {
    Write-Host "Fetching ONNX Runtime $version (shallow, with submodules)..."
    git -c core.longpaths=true clone --depth 1 --branch "v$version" --recurse-submodules --shallow-submodules $repository $Work
    if ($LASTEXITCODE -ne 0) { throw "git clone failed" }
    git -C $Work config core.longpaths true
}

$head = (git -C $Work rev-parse HEAD).Trim()
if ($head -ne $commit) {
    throw "The source at $Work is $head, not v$version ($commit). The tag may have moved: check it before building."
}

# ---- Build --------------------------------------------------------------------------------------
# --no_telemetry: 1.32 turns telemetry on by default in builds from source; Label's never send any.
$flags = @(
    '--config', 'Release',
    '--build_shared_lib',
    '--no_telemetry',
    '--skip_tests',
    '--targets', 'onnxruntime',        # the library only: its test programs take longer than it does
    '--parallel', "$Parallel",
    '--cmake_generator', 'Visual Studio 17 2022',
    '--compile_no_warning_as_error',
    '--skip_submodule_sync'
)
$buildDir = "$Work\build\Windows"

Write-Host "Building (this takes a while)..."
Push-Location $Work
try {
    python tools\ci_build\build.py --build_dir $buildDir @flags
    if ($LASTEXITCODE -ne 0) { throw "The ONNX Runtime build failed (exit $LASTEXITCODE)." }
} finally {
    Pop-Location
}

# ---- Pack ---------------------------------------------------------------------------------------
$release = "$buildDir\Release\Release"
foreach ($f in 'onnxruntime.dll', 'onnxruntime.lib') {
    if (-not (Test-Path "$release\$f")) { throw "The build has no $release\$f." }
}

if (Test-Path $Out) { Remove-Item -Recurse -Force $Out }
New-Item -ItemType Directory -Force "$Out\include", "$Out\lib" | Out-Null

Copy-Item "$Work\include\onnxruntime\core\session\*.h" "$Out\include\"
Copy-Item "$release\onnxruntime.dll", "$release\onnxruntime.lib" "$Out\lib\"
Copy-Item "$Work\LICENSE", "$Work\ThirdPartyNotices.txt" $Out

$msvc = (Get-ChildItem "$buildDir\Release\CMakeFiles\*\CMakeCXXCompiler.cmake" -ErrorAction SilentlyContinue |
         Select-Object -First 1 | Get-Content | Select-String 'CMAKE_CXX_COMPILER_VERSION' | Select-Object -First 1)
@(
    "ONNX Runtime $version, built from source for Label's voice helper."
    "Source: $repository at v$version ($commit)"
    "Flags: $($flags -join ' ')"
    "Compiler: $msvc"
    "Built: $(Get-Date -Format 'yyyy-MM-dd HH:mm') on $([System.Environment]::OSVersion.VersionString)"
) | Set-Content -Encoding utf8 "$Out\BUILD-INFO.txt"

Get-ChildItem -Recurse -File $Out | Where-Object Name -ne 'SHA256SUMS.txt' | Sort-Object FullName | ForEach-Object {
    "{0}  {1}" -f (Get-FileHash -Algorithm SHA256 $_.FullName).Hash.ToLower(), $_.FullName.Substring($Out.Length + 1).Replace('\', '/')
} | Set-Content -Encoding utf8 "$Out\SHA256SUMS.txt"

Write-Host "Done: $Out"
Write-Host "Configure Label with: cmake --preset windows -DLABEL_ORT_BUILD=`"$Out`""
