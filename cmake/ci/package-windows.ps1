[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $HostBuild,
    [Parameter(Mandatory)] [string] $MsvcBuild,
    [Parameter(Mandatory)] [string] $RuntimeBin,
    [Parameter(Mandatory)] [string] $Output,
    [Parameter(Mandatory)] [string] $SourceCommit,
    [string] $TsduckForkRoot = $env:QVN_TSDUCK_FORK_ROOT,
    # The MSYS2 environment that built the host, as NativePackageContracts.psm1 lists them.
    [string] $Environment = 'UCRT64',
    [string] $VcpkgInstalled
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '../NativePackageContracts.psm1') -Force
$windows = Get-WindowsEnvironment $Environment
$RuntimeBin = (Resolve-Path -LiteralPath $RuntimeBin).Path
$MsvcBuild = (Resolve-Path -LiteralPath $MsvcBuild).Path
$HostBuild = (Resolve-Path -LiteralPath $HostBuild).Path
$root = Join-Path (Split-Path $RuntimeBin -Parent) 'share/licenses'
if (-not $VcpkgInstalled) { $VcpkgInstalled = Join-Path $MsvcBuild 'vcpkg_installed' }
$vcShare = Join-Path $VcpkgInstalled "$($windows.VcpkgTriplet)/share"
$licences = @{}
foreach ($component in $windows.RuntimeLicences.Keys) {
    $licences["$($windows.LicencePrefix)-$component"] = Join-Path $root $windows.RuntimeLicences[$component]
}
foreach ($component in @('brotli','fmt','openssl','spdlog','zlib','zstd')) {
    $licences["$($windows.LicencePrefix)-$component"] = Join-Path $root $component
}
foreach ($component in @('openssl','fmt','spdlog','nlohmann-json','sentry-native')) {
    $licences["msvc-$component"] = Join-Path $vcShare $component
}
if (Test-Path -LiteralPath (Join-Path $vcShare 'zlib') -PathType Container) {
    $licences['msvc-zlib'] = Join-Path $vcShare 'zlib'
}
$runtime = @($RuntimeBin)
if (-not $env:VCToolsRedistDir) { throw 'VC redistributable directory is required' }
$crtDirectories = @(Get-ChildItem (Join-Path $env:VCToolsRedistDir $windows.RedistFolder) -Directory -Filter 'Microsoft.VC*.CRT' | ForEach-Object FullName)
if ($crtDirectories.Count -eq 0) { throw "VC $($windows.RedistFolder) redistributable runtime is missing" }
$runtime += $crtDirectories
$package = @{
    Rid = $windows.Rid
    Executable = (Join-Path $HostBuild 'src/host/qvntuner.exe')
    Output = $Output
    SourceCommit = $SourceCommit
    RuntimeDirectory = $runtime
    NamedLicenseDirectory = $licences
    BridgeBuild = $MsvcBuild
    Live555Copyright = (Join-Path $vcShare 'live555/copyright')
    WindowsEnvironment = $windows.Name
}
$package.TsduckForkRoot = $TsduckForkRoot
& (Join-Path $PSScriptRoot '../PackageNative.ps1') @package
