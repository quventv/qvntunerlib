[CmdletBinding()]
param(
    [Parameter(Mandatory)] [ValidateSet('osx-x64','osx-arm64')] [string] $Rid,
    [Parameter(Mandatory)] [string] $Build,
    [Parameter(Mandatory)] [string] $BridgeBuild,
    [Parameter(Mandatory)] [string] $Output,
    [Parameter(Mandatory)] [string] $SourceCommit,
    [Parameter(Mandatory)] [string] $TsduckRevisionFile,
    [Parameter(Mandatory)] [string] $CompilerPrefix,
    [Parameter(Mandatory)] [string] $OpenSslPrefix,
    [Parameter(Mandatory)] [string] $HostedDriver,
    [version] $MinimumMacOS = [version]'26.0',
    [string] $SigningIdentity,
    [string] $NotaryProfile
)
$ErrorActionPreference = 'Stop'
if (-not $env:TSDUCK) { throw 'TSDUCK must name the prefix built from the pinned producer' }
$Build = (Resolve-Path -LiteralPath $Build).Path
$CompilerPrefix = (Resolve-Path -LiteralPath $CompilerPrefix).Path
$OpenSslPrefix = (Resolve-Path -LiteralPath $OpenSslPrefix).Path
$share = Join-Path $Build "vcpkg_installed/$($Rid.Substring(4))-osx/share"
$licences = @{}
foreach ($component in @('fmt','spdlog','nlohmann-json','curl','openssl','sentry-native','zlib')) {
    $licences[$component] = Join-Path $share $component
}
$licences['libstdcxx'] = $CompilerPrefix
$licences['libgcc'] = $CompilerPrefix
# The libraries TSDuck loads; the entry named openssl covers the copy linked into the host.
$licences['openssl-runtime'] = $OpenSslPrefix
$package = @{
    Rid = $Rid
    Executable = (Join-Path $Build 'src/host/qvntuner')
    Output = $Output
    SourceCommit = $SourceCommit
    BridgeBuild = $BridgeBuild
    NamedLicenseDirectory = $licences
    RuntimeDirectory = @((Join-Path $env:TSDUCK 'lib'), (Join-Path $CompilerPrefix 'lib/gcc/current'), (Join-Path $OpenSslPrefix 'lib'))
    TsduckRevisionFile = $TsduckRevisionFile
    MinimumMacOS = $MinimumMacOS
    SigningIdentity = $SigningIdentity
    NotaryProfile = $NotaryProfile
    HostedDriver = $HostedDriver
}
& (Join-Path $PSScriptRoot '../PackageNative.ps1') @package
