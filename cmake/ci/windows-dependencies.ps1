[CmdletBinding()]
param([string] $WorkRoot = $env:RUNNER_TEMP)
$ErrorActionPreference = 'Stop'
if (-not $WorkRoot) { throw 'A work root is required' }
Import-Module (Join-Path $PSScriptRoot '../NativePackageContracts.psm1') -Force
$revision = Get-PinnedTsduckRevision

function Sync-PinnedCheckout {
    param([string] $Url, [string] $Path, [string] $Revision)
    if (-not (Test-Path -LiteralPath (Join-Path $Path '.git'))) {
        git clone --filter=blob:none --no-checkout $Url $Path
        if ($LASTEXITCODE -ne 0) { throw "Clone of $Url failed" }
    }
    git -C $Path cat-file -e "$Revision^{commit}" 2>$null
    if ($LASTEXITCODE -ne 0) {
        git -C $Path fetch --filter=blob:none origin $Revision
        if ($LASTEXITCODE -ne 0) { throw "Fetch of $Revision from $Url failed" }
    }
    git -C $Path checkout --force --detach $Revision
    if ($LASTEXITCODE -ne 0) { throw "Checkout of $Revision failed" }
    Assert-NativeCheckout $Path $Revision
}

# Kept between runs: the fork and vcpkg are fetched only for a revision they lack, and msbuild is incremental.
$fork = Join-Path $WorkRoot 'tsduck-fork'
Sync-PinnedCheckout 'https://github.com/quventv/tsduck.git' $fork $revision
$env:PreferredToolArchitecture = 'x64'
& msbuild (Join-Path $fork 'scripts/msvc/tsduck.sln') /nologo /maxcpucount:2 /property:Configuration=Release /property:Platform=x64 '/target:tscoredll;tsduckdll;tsp;tsplugin_inject'
if ($LASTEXITCODE -ne 0) { throw 'TSDuck producer build failed' }
Assert-NativeCheckout $fork $revision
$env:TSDUCK = Join-Path $WorkRoot 'tsduck-sdk'
if (Test-Path -LiteralPath $env:TSDUCK) { Remove-Item -LiteralPath $env:TSDUCK -Recurse -Force }
& (Join-Path $PSScriptRoot 'stage-tsduck-sdk.ps1') -ForkRoot $fork -Output $env:TSDUCK
$env:QVN_TSDUCK_FORK_ROOT = $fork
$baseline = (Get-Content -LiteralPath (Join-Path $PSScriptRoot '../../vcpkg.json') -Raw | ConvertFrom-Json).'builtin-baseline'
if ($baseline -cnotmatch '^[0-9a-f]{40}$') { throw 'Invalid vcpkg baseline' }
$env:VCPKG_ROOT = Join-Path $WorkRoot 'vcpkg'
$before = (Test-Path -LiteralPath (Join-Path $env:VCPKG_ROOT '.git')) ? (git -C $env:VCPKG_ROOT rev-parse HEAD 2>$null) : $null
Sync-PinnedCheckout 'https://github.com/microsoft/vcpkg.git' $env:VCPKG_ROOT $baseline
if ($before -cne $baseline -or -not (Test-Path -LiteralPath (Join-Path $env:VCPKG_ROOT 'vcpkg.exe') -PathType Leaf)) {
    & (Join-Path $env:VCPKG_ROOT 'bootstrap-vcpkg.bat') -disableMetrics
    if ($LASTEXITCODE -ne 0) { throw 'vcpkg bootstrap failed' }
}
if ($env:GITHUB_ENV) {
    "TSDUCK=$env:TSDUCK" >> $env:GITHUB_ENV
    "QVN_TSDUCK_FORK_ROOT=$env:QVN_TSDUCK_FORK_ROOT" >> $env:GITHUB_ENV
    "VCPKG_ROOT=$env:VCPKG_ROOT" >> $env:GITHUB_ENV
}
