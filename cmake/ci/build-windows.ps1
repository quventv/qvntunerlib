[CmdletBinding()]
param(
    [Parameter(Mandatory)] [ValidatePattern('^[0-9a-f]{40}$')] [string] $SourceCommit,
    [Parameter(Mandatory)] [string] $WorkRoot,
    [Parameter(Mandatory)] [string] $Output,
    [string] $Msys2Root = 'C:\msys64'
)
# Runs in a Visual Studio x64 developer environment; the work root is kept and reused between runs.
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
Import-Module (Join-Path $root 'cmake/NativePackageContracts.psm1') -Force
Assert-NativeCheckout $root $SourceCommit
if (-not $env:VCToolsRedistDir -or -not (Get-Command cl.exe -CommandType Application -ErrorAction SilentlyContinue)) {
    throw 'A Visual Studio x64 developer environment is required'
}
# vcvarsall leaves out the Ninja that Visual Studio carries beside its CMake.
if (-not (Get-Command ninja.exe -CommandType Application -ErrorAction SilentlyContinue)) {
    $ninja = $env:VSINSTALLDIR ? (Join-Path $env:VSINSTALLDIR 'Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja') : ''
    if (-not $ninja -or -not (Test-Path -LiteralPath (Join-Path $ninja 'ninja.exe') -PathType Leaf)) { throw 'Ninja is required on PATH or in the Visual Studio installation' }
    $env:PATH = "$ninja;$env:PATH"
}
$bash = Join-Path $Msys2Root 'usr/bin/bash.exe'
if (-not (Test-Path -LiteralPath $bash -PathType Leaf)) { throw "MSYS2 is required at $Msys2Root" }
New-Item -ItemType Directory -Path $WorkRoot -Force | Out-Null
$WorkRoot = (Resolve-Path -LiteralPath $WorkRoot).Path

. (Join-Path $PSScriptRoot 'windows-dependencies.ps1') -WorkRoot $WorkRoot
$msvc = Join-Path $WorkRoot 'msvc'
# A kept build tree configured from another checkout is refused by CMake, so it starts again.
foreach ($tree in @($msvc, (Join-Path $WorkRoot 'gcc'))) {
    $cache = Join-Path $tree 'CMakeCache.txt'
    if (-not (Test-Path -LiteralPath $cache -PathType Leaf)) { continue }
    $configured = (Select-String -LiteralPath $cache -Pattern '^CMAKE_HOME_DIRECTORY:INTERNAL=(.+)$' | Select-Object -First 1).Matches.Groups[1].Value
    if (-not $configured -or [IO.Path]::GetFullPath($configured) -ne [IO.Path]::GetFullPath($root)) { Remove-Item -LiteralPath $tree -Recurse -Force }
}
Push-Location $root
try {
    cmake --preset msvc -B $msvc -DCMAKE_BUILD_TYPE=Release "-DQVN_SOURCE_COMMIT=$SourceCommit" "-DQVN_HOST_TSP=$env:QVN_TSDUCK_FORK_ROOT/bin/Release-x64/tsp.exe"
    if ($LASTEXITCODE -ne 0) { throw 'MSVC configure failed' }
    cmake --build $msvc --target qvn_tsduck_bridge qvn_satip_bridge --parallel 4
    if ($LASTEXITCODE -ne 0) { throw 'MSVC bridge build failed' }
}
finally { Pop-Location }

$env:MSYSTEM = 'UCRT64'
$env:CHERE_INVOKING = '1'
$env:MSYS2_PATH_TYPE = 'inherit'
$env:QVN_SOURCE_ROOT = $root.Replace('\', '/')
$env:QVN_MSVC_BUILD = $msvc.Replace('\', '/')
$env:QVN_GCC_BUILD = (Join-Path $WorkRoot 'gcc').Replace('\', '/')
$env:QVN_OUTPUT = $Output.Replace('\', '/')
$env:QVN_SOURCE_COMMIT = $SourceCommit
$gcc = @'
set -euo pipefail
cd "$QVN_SOURCE_ROOT"
g++ --version | head -1
cmake --preset gcc -B "$QVN_GCC_BUILD" -DCMAKE_BUILD_TYPE=Release \
  -DQVN_TSDUCK_BRIDGE_DIR="$QVN_MSVC_BUILD/src/adapters/tsduck" -DQVN_SATIP_BRIDGE_DIR="$QVN_MSVC_BUILD/src/delivery" \
  -DQVN_SENTRY=ON -DQVN_SENTRY_PREFIX="$QVN_MSVC_BUILD/vcpkg_installed/x64-windows" \
  -DQVN_HOST_POWERSHELL="$(cygpath -m "$(command -v pwsh.exe)")" -DQVN_HOST_TSP="$(cygpath -m "$QVN_TSDUCK_FORK_ROOT")/bin/Release-x64/tsp.exe" \
  -DQVN_SOURCE_COMMIT="$QVN_SOURCE_COMMIT"
cmake --build "$QVN_GCC_BUILD" --parallel 4
pwsh.exe -NoProfile -File "$(cygpath -m cmake/Invoke-SafeNativeTests.ps1)" -CTest "$(cygpath -m "$(command -v ctest)")" -Build "$QVN_GCC_BUILD"
pwsh.exe -NoProfile -File "$(cygpath -m cmake/ci/package-windows.ps1)" -GccBuild "$QVN_GCC_BUILD" -MsvcBuild "$QVN_MSVC_BUILD" \
  -RuntimeBin "$(cygpath -w "$MSYSTEM_PREFIX/bin")" -Output "$QVN_OUTPUT" -SourceCommit "$QVN_SOURCE_COMMIT"
'@
& $bash -lc $gcc.Replace("`r`n", "`n")
if ($LASTEXITCODE -ne 0) { throw 'GCC build, tests or packaging failed' }
