$ErrorActionPreference = 'Stop'
$revision = '9c599d7672e22e89954a37295a604e49efea3b52'
$fork = Join-Path $env:RUNNER_TEMP 'tsduck-fork'
git clone --filter=blob:none --no-checkout https://github.com/nickayl/tsduck.git $fork
if ($LASTEXITCODE -ne 0) { throw 'TSDuck clone failed' }
git -C $fork checkout --detach $revision
if ($LASTEXITCODE -ne 0) { throw 'TSDuck checkout failed' }
Import-Module (Join-Path $PSScriptRoot '../NativePackageContracts.psm1') -Force
Assert-NativeCheckout $fork $revision
$env:PreferredToolArchitecture = 'x64'
& msbuild (Join-Path $fork 'scripts/msvc/tsduck.sln') /nologo /maxcpucount:2 /property:Configuration=Release /property:Platform=x64 '/target:tscoredll;tsduckdll;tsp;tsplugin_inject'
if ($LASTEXITCODE -ne 0) { throw 'TSDuck producer build failed' }
Assert-NativeCheckout $fork $revision
$env:TSDUCK = Join-Path $env:RUNNER_TEMP 'tsduck-sdk'
& (Join-Path $PSScriptRoot 'stage-tsduck-sdk.ps1') -ForkRoot $fork -Output $env:TSDUCK
"TSDUCK=$env:TSDUCK" >> $env:GITHUB_ENV
$env:QVN_TSDUCK_FORK_ROOT = $fork
"QVN_TSDUCK_FORK_ROOT=$env:QVN_TSDUCK_FORK_ROOT" >> $env:GITHUB_ENV
$baseline = (Get-Content -LiteralPath 'vcpkg.json' -Raw | ConvertFrom-Json).'builtin-baseline'
if ($baseline -cnotmatch '^[0-9a-f]{40}$') { throw 'Invalid vcpkg baseline' }
$env:VCPKG_ROOT = Join-Path $env:RUNNER_TEMP 'vcpkg'
git clone --filter=blob:none --no-checkout https://github.com/microsoft/vcpkg.git $env:VCPKG_ROOT
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
git -C $env:VCPKG_ROOT checkout --detach $baseline
if ($LASTEXITCODE -ne 0 -or (git -C $env:VCPKG_ROOT rev-parse HEAD).Trim() -cne $baseline) { throw 'vcpkg revision mismatch' }
& (Join-Path $env:VCPKG_ROOT 'bootstrap-vcpkg.bat') -disableMetrics
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
"VCPKG_ROOT=$env:VCPKG_ROOT" >> $env:GITHUB_ENV
