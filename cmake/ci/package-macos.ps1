[CmdletBinding()]
param(
    [Parameter(Mandatory)] [ValidateSet('osx-x64','osx-arm64')] [string] $Rid,
    [Parameter(Mandatory)] [string] $Build,
    [Parameter(Mandatory)] [string] $BridgeBuild,
    [Parameter(Mandatory)] [string] $Output,
    [Parameter(Mandatory)] [string] $SourceCommit,
    [Parameter(Mandatory)] [string] $TsduckRevisionFile,
    [Parameter(Mandatory)] [string] $OpenSslPrefix,
    [Parameter(Mandatory)] [string] $HostedDriver,
    [Parameter(Mandatory)] [string] $HostedDriverVersion,
    [Parameter(Mandatory)] [string] $HostedDriverRevision,
    [version] $MinimumMacOS = [version]'14.0',
    [string] $VcpkgInstalled,
    [string] $SigningIdentity,
    [string] $NotaryProfile
)
$ErrorActionPreference = 'Stop'
if (-not $env:TSDUCK) { throw 'TSDUCK must name the prefix built from the pinned producer' }
$Build = (Resolve-Path -LiteralPath $Build).Path
$OpenSslPrefix = (Resolve-Path -LiteralPath $OpenSslPrefix).Path
if (-not $VcpkgInstalled) { $VcpkgInstalled = Join-Path $Build 'vcpkg_installed' }
$share = Join-Path $VcpkgInstalled "$($Rid.Substring(4))-osx/share"
$licences = @{}
foreach ($component in @('fmt','spdlog','nlohmann-json','curl','openssl','sentry-native','zlib')) {
    $licences[$component] = Join-Path $share $component
}
# The libraries TSDuck loads; the entry named openssl covers the copy linked into the host.
$licences['openssl-runtime'] = $OpenSslPrefix
$package = @{
    Rid = $Rid
    Executable = (Join-Path $Build 'src/host/qvntuner')
    Output = $Output
    SourceCommit = $SourceCommit
    BridgeBuild = $BridgeBuild
    NamedLicenseDirectory = $licences
    RuntimeDirectory = @((Join-Path $env:TSDUCK 'lib'), (Join-Path $OpenSslPrefix 'lib'))
    TsduckRevisionFile = $TsduckRevisionFile
    MinimumMacOS = $MinimumMacOS
    SigningIdentity = $SigningIdentity
    NotaryProfile = $NotaryProfile
    HostedDriver = $HostedDriver
    HostedDriverVersion = $HostedDriverVersion
    HostedDriverRevision = $HostedDriverRevision
}
& (Join-Path $PSScriptRoot '../PackageNative.ps1') @package
