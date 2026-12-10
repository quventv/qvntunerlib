[CmdletBinding()]
param(
    [Parameter(Mandatory)] [ValidateSet('linux-x64','linux-arm64')] [string] $Rid,
    [Parameter(Mandatory)] [string] $Build,
    [Parameter(Mandatory)] [string] $Output,
    [Parameter(Mandatory)] [string] $SourceCommit,
    [string] $ContainerDigest,
    [string] $ContainerImageId,
    [version] $MinimumGlibc = [version]'2.35',
    [Parameter(Mandatory)] [string] $TsduckRevisionFile
)
$ErrorActionPreference = 'Stop'
$Build = (Resolve-Path -LiteralPath $Build).Path
$triplet = $Rid.Substring(6) + '-linux'
$share = Join-Path $Build "vcpkg_installed/$triplet/share"
$licences = @{}
foreach ($component in @('fmt','spdlog','nlohmann-json')) {
    $licences[$component] = Join-Path $share $component
}
foreach ($component in @('curl','liblzma','libunwind','openssl','sentry-native','zlib')) {
    $directory = Join-Path $share $component
    $licences[$component] = $directory
}
# The builder image names the folder that holds the licence of the compiler it built; a distribution compiler keeps it in the system folder.
$compilerDocs = if ($env:QVN_GCC_DOC) { $env:QVN_GCC_DOC } else { '/usr/share/doc' }
$licences['libstdcxx'] = Join-Path $compilerDocs 'libstdc++6'
$licences['libgcc'] = Join-Path $compilerDocs 'libgcc-s1'
$package = @{
    Rid = $Rid
    Executable = (Join-Path $Build 'src/host/qvntuner')
    Output = $Output
    SourceCommit = $SourceCommit
    NamedLicenseDirectory = $licences
    MinimumGlibc = $MinimumGlibc
}
if ($ContainerDigest) { $package.ContainerDigest = $ContainerDigest }
if ($ContainerImageId) { $package.ContainerImageId = $ContainerImageId }
$package.TsduckRevisionFile = $TsduckRevisionFile
& (Join-Path $PSScriptRoot '../PackageNative.ps1') @package
