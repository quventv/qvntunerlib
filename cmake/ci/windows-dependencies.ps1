[CmdletBinding()]
param(
    [string] $WorkRoot = $env:RUNNER_TEMP,
    # The MSYS2 environment of the host; the fork is built for its machine.
    [string] $Environment = 'UCRT64')
$ErrorActionPreference = 'Stop'
if (-not $WorkRoot) { throw 'A work root is required' }
Import-Module (Join-Path $PSScriptRoot '../NativePackageContracts.psm1') -Force
$windows = Get-WindowsEnvironment $Environment
$revision = Get-PinnedTsduckRevision

function Sync-PinnedCheckout {
    param([string] $Url, [string] $Path, [string] $Revision, [switch] $Complete)
    # A complete clone holds every object, so nothing is fetched while the checkout is read.
    if ($Complete -and (Test-Path -LiteralPath (Join-Path $Path '.git')) -and (git -C $Path config --get remote.origin.promisor) -eq 'true') {
        Remove-Item -LiteralPath $Path -Recurse -Force
    }
    $filter = $Complete ? @() : @('--filter=blob:none')
    if (-not (Test-Path -LiteralPath (Join-Path $Path '.git'))) {
        git clone @filter --no-checkout $Url $Path
        if ($LASTEXITCODE -ne 0) { throw "Clone of $Url failed" }
    }
    git -C $Path cat-file -e "$Revision^{commit}" 2>$null
    if ($LASTEXITCODE -ne 0) {
        git -C $Path fetch @filter origin $Revision
        if ($LASTEXITCODE -ne 0) { throw "Fetch of $Revision from $Url failed" }
    }
    git -C $Path checkout --force --detach $Revision
    if ($LASTEXITCODE -ne 0) { throw "Checkout of $Revision failed" }
    Assert-NativeCheckout $Path $Revision
}

# Kept between runs: the fork and vcpkg are fetched only for a revision they lack, and msbuild is incremental.
$fork = Join-Path $WorkRoot 'tsduck-fork'
Sync-PinnedCheckout 'https://github.com/quventv/tsduck.git' $fork $revision
# An x64 machine runs the 64-bit compilers; an Arm machine keeps its native ones.
if ([Runtime.InteropServices.RuntimeInformation]::OSArchitecture -eq [Runtime.InteropServices.Architecture]::X64) { $env:PreferredToolArchitecture = 'x64' }
& msbuild (Join-Path $fork 'scripts/msvc/tsduck.sln') /nologo /maxcpucount /nodeReuse:false /property:Configuration=Release "/property:Platform=$($windows.MsvcPlatform)" '/target:tscoredll;tsduckdll;tsp;tsplugin_inject'
if ($LASTEXITCODE -ne 0) { throw 'TSDuck producer build failed' }
Assert-NativeCheckout $fork $revision
$env:TSDUCK = Join-Path $WorkRoot 'tsduck-sdk'
if (Test-Path -LiteralPath $env:TSDUCK) { Remove-Item -LiteralPath $env:TSDUCK -Recurse -Force }
& (Join-Path $PSScriptRoot 'stage-tsduck-sdk.ps1') -ForkRoot $fork -Output $env:TSDUCK -Environment $windows.Name
$env:QVN_TSDUCK_FORK_ROOT = $fork
$baseline = (Get-Content -LiteralPath (Join-Path $PSScriptRoot '../../vcpkg.json') -Raw | ConvertFrom-Json).'builtin-baseline'
if ($baseline -cnotmatch '^[0-9a-f]{40}$') { throw 'Invalid vcpkg baseline' }
$env:VCPKG_ROOT = Join-Path $WorkRoot 'vcpkg'
$before = (Test-Path -LiteralPath (Join-Path $env:VCPKG_ROOT '.git')) ? (git -C $env:VCPKG_ROOT rev-parse HEAD 2>$null) : $null
# vcpkg on Windows fails to fetch the port files a blobless clone lacks ("Could not resolve host").
Sync-PinnedCheckout 'https://github.com/microsoft/vcpkg.git' $env:VCPKG_ROOT $baseline -Complete
if ($before -cne $baseline -or -not (Test-Path -LiteralPath (Join-Path $env:VCPKG_ROOT 'vcpkg.exe') -PathType Leaf)) {
    & (Join-Path $env:VCPKG_ROOT 'bootstrap-vcpkg.bat') -disableMetrics
    if ($LASTEXITCODE -ne 0) { throw 'vcpkg bootstrap failed' }
}
# Reuses only binaries built under this input root.
$env:VCPKG_DEFAULT_BINARY_CACHE = Join-Path $WorkRoot 'binary-cache-v1'
New-Item -ItemType Directory -Path $env:VCPKG_DEFAULT_BINARY_CACHE -Force | Out-Null
$env:VCPKG_BINARY_SOURCES = "clear;files,$env:VCPKG_DEFAULT_BINARY_CACHE,readwrite"
if ($env:GITHUB_ENV) {
    "TSDUCK=$env:TSDUCK" >> $env:GITHUB_ENV
    "QVN_TSDUCK_FORK_ROOT=$env:QVN_TSDUCK_FORK_ROOT" >> $env:GITHUB_ENV
    "VCPKG_ROOT=$env:VCPKG_ROOT" >> $env:GITHUB_ENV
    "VCPKG_DEFAULT_BINARY_CACHE=$env:VCPKG_DEFAULT_BINARY_CACHE" >> $env:GITHUB_ENV
    "VCPKG_BINARY_SOURCES=$env:VCPKG_BINARY_SOURCES" >> $env:GITHUB_ENV
}
