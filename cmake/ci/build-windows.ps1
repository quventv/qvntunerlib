[CmdletBinding()]
param(
    [Parameter(Mandatory)] [ValidatePattern('^[0-9a-f]{40}$')] [string] $SourceCommit,
    [Parameter(Mandatory)] [string] $WorkRoot,
    [Parameter(Mandatory)] [string] $Output,
    [string] $Msys2Root = 'C:\msys64',
    # The MSYS2 environment that builds the host: UCRT64 (GCC, x64), CLANGARM64 (clang, Arm64), CLANG64 (clang, x64).
    [string] $Environment = 'UCRT64',
    # One run per environment uses this absolute root for cached native inputs.
    [ValidateScript({[IO.Path]::IsPathFullyQualified($_)})] [string] $DependencyRoot = (Join-Path $env:SystemDrive 'qvn-native-inputs')
)
# Runs in a Visual Studio developer environment for the machine of the host; the work root is kept and reused between runs.
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
Import-Module (Join-Path $root 'cmake/NativePackageContracts.psm1') -Force
Assert-NativeCheckout $root $SourceCommit
$windows = Get-WindowsEnvironment $Environment
$versionSuffix = Get-VersionSuffix
# Without a suffix, -U lets the source default apply.
$suffixArgument = $versionSuffix ? "-DQVN_VERSION_SUFFIX=$versionSuffix" : '-UQVN_VERSION_SUFFIX'
if (-not $env:VCToolsRedistDir -or -not (Get-Command cl.exe -CommandType Application -ErrorAction SilentlyContinue)) {
    throw "A Visual Studio $($windows.RedistFolder) developer environment is required"
}
# A developer environment for another machine would build bridges the host cannot load.
if ($env:VSCMD_ARG_TGT_ARCH -and $env:VSCMD_ARG_TGT_ARCH -cne $windows.RedistFolder) {
    throw "The developer environment targets $env:VSCMD_ARG_TGT_ARCH, not $($windows.RedistFolder)"
}
# vcvarsall leaves out the Ninja that Visual Studio carries beside its CMake.
if (-not (Get-Command ninja.exe -CommandType Application -ErrorAction SilentlyContinue)) {
    $ninja = $env:VSINSTALLDIR ? (Join-Path $env:VSINSTALLDIR 'Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja') : ''
    if (-not $ninja -or -not (Test-Path -LiteralPath (Join-Path $ninja 'ninja.exe') -PathType Leaf)) { throw 'Ninja is required on PATH or in the Visual Studio installation' }
    $env:PATH = "$ninja;$env:PATH"
}
$bash = Join-Path $Msys2Root 'usr/bin/bash.exe'
if (-not (Test-Path -LiteralPath $bash -PathType Leaf)) { throw "MSYS2 is required at $Msys2Root" }
$dependencyWork = Join-Path ([IO.Path]::GetFullPath($DependencyRoot)) $windows.Name
$profileRoot = if ($env:USERPROFILE) { [IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetFullPath($env:USERPROFILE)) + [IO.Path]::DirectorySeparatorChar } else { '' }
if ($dependencyWork -match '^[A-Za-z]:[/\\]Users[/\\]' -or
    ($profileRoot -and $dependencyWork.StartsWith($profileRoot, [StringComparison]::OrdinalIgnoreCase))) {
    throw 'The dependency root must be outside user profile folders'
}
New-Item -ItemType Directory -Path $WorkRoot -Force | Out-Null
$WorkRoot = (Resolve-Path -LiteralPath $WorkRoot).Path

& (Join-Path $PSScriptRoot 'windows-dependencies.ps1') -WorkRoot $dependencyWork -Environment $windows.Name
$vcpkgInstalled = Join-Path $dependencyWork 'vcpkg_installed'
$msvc = Join-Path $WorkRoot 'msvc'
# A kept build tree configured from another checkout is refused by CMake, so it starts again.
$hostTree = Join-Path $WorkRoot $windows.HostTree
foreach ($tree in @($msvc, $hostTree)) {
    $cache = Join-Path $tree 'CMakeCache.txt'
    if (-not (Test-Path -LiteralPath $cache -PathType Leaf)) { continue }
    $configured = (Select-String -LiteralPath $cache -Pattern '^CMAKE_HOME_DIRECTORY:INTERNAL=(.+)$' | Select-Object -First 1).Matches.Groups[1].Value
    if (-not $configured -or [IO.Path]::GetFullPath($configured) -ne [IO.Path]::GetFullPath($root)) { Remove-Item -LiteralPath $tree -Recurse -Force }
}
$reset = @()
$msvcCache = Join-Path $msvc 'CMakeCache.txt'
if (Test-Path -LiteralPath $msvcCache -PathType Leaf) {
    $previous = @(Select-String -LiteralPath $msvcCache -Pattern '^VCPKG_INSTALLED_DIR:PATH=(.+)$')
    if ($previous.Count -ne 1 -or [IO.Path]::GetFullPath($previous[0].Matches[0].Groups[1].Value) -ne [IO.Path]::GetFullPath($vcpkgInstalled)) { $reset = @('--fresh') }
}
Push-Location $root
try {
    cmake --preset msvc -B $msvc @reset -DCMAKE_BUILD_TYPE=Release "-DVCPKG_INSTALLED_DIR=$vcpkgInstalled" "-DVCPKG_TARGET_TRIPLET=$($windows.VcpkgTriplet)" "-DQVN_SOURCE_COMMIT=$SourceCommit" $suffixArgument `
        "-DQVN_HOST_TSP=$env:QVN_TSDUCK_FORK_ROOT/bin/Release-$($windows.MsvcPlatform)/tsp.exe"
    if ($LASTEXITCODE -ne 0) { throw 'MSVC configure failed' }
    cmake --build $msvc --target qvn_tsduck_bridge qvn_satip_bridge --parallel
    if ($LASTEXITCODE -ne 0) { throw 'MSVC bridge build failed' }
}
finally { Pop-Location }

$env:MSYSTEM = $windows.Name
$env:CHERE_INVOKING = '1'
$env:MSYS2_PATH_TYPE = 'inherit'
$env:QVN_SOURCE_ROOT = $root.Replace('\', '/')
$env:QVN_MSVC_BUILD = $msvc.Replace('\', '/')
$env:QVN_VCPKG_INSTALLED = $vcpkgInstalled.Replace('\', '/')
$env:QVN_HOST_BUILD = $hostTree.Replace('\', '/')
$env:QVN_HOST_PRESET = $windows.Preset
$env:QVN_HOST_COMPILER = $windows.Compiler
$env:QVN_TRIPLET = $windows.VcpkgTriplet
$env:QVN_MSVC_PLATFORM = $windows.MsvcPlatform
$env:QVN_ENVIRONMENT = $windows.Name
$env:QVN_OUTPUT = $Output.Replace('\', '/')
$env:QVN_SOURCE_COMMIT = $SourceCommit
$env:QVN_VERSION_SUFFIX = $versionSuffix
$env:QVN_VERSION_ARGUMENT = $suffixArgument
$hostScript = @'
set -euo pipefail
cd "$QVN_SOURCE_ROOT"
"$QVN_HOST_COMPILER" --version | head -1
cmake --preset "$QVN_HOST_PRESET" -B "$QVN_HOST_BUILD" -DCMAKE_BUILD_TYPE=Release \
  -DQVN_TSDUCK_BRIDGE_DIR="$QVN_MSVC_BUILD/src/adapters/tsduck" -DQVN_SATIP_BRIDGE_DIR="$QVN_MSVC_BUILD/src/adapters/satip" \
  -DQVN_SENTRY=ON -DQVN_SENTRY_PREFIX="$QVN_VCPKG_INSTALLED/$QVN_TRIPLET" -Dsentry_DIR="$QVN_VCPKG_INSTALLED/$QVN_TRIPLET/share/sentry" \
  -DQVN_HOST_POWERSHELL="$(cygpath -m "$(command -v pwsh.exe)")" -DQVN_HOST_TSP="$(cygpath -m "$QVN_TSDUCK_FORK_ROOT")/bin/Release-$QVN_MSVC_PLATFORM/tsp.exe" \
  -DQVN_SOURCE_COMMIT="$QVN_SOURCE_COMMIT" "$QVN_VERSION_ARGUMENT"
cmake --build "$QVN_HOST_BUILD" --parallel
pwsh.exe -NoProfile -File "$(cygpath -m cmake/Invoke-SafeNativeTests.ps1)" -CTest "$(cygpath -m "$(command -v ctest)")" -Build "$QVN_HOST_BUILD"
pwsh.exe -NoProfile -File "$(cygpath -m cmake/ci/package-windows.ps1)" -HostBuild "$QVN_HOST_BUILD" -MsvcBuild "$QVN_MSVC_BUILD" \
  -RuntimeBin "$(cygpath -w "$MSYSTEM_PREFIX/bin")" -Output "$QVN_OUTPUT" -SourceCommit "$QVN_SOURCE_COMMIT" -Environment "$QVN_ENVIRONMENT" -VcpkgInstalled "$QVN_VCPKG_INSTALLED"
'@
& $bash -lc $hostScript.Replace("`r`n", "`n")
if ($LASTEXITCODE -ne 0) { throw "The $($windows.Name) host build, tests or packaging failed" }
