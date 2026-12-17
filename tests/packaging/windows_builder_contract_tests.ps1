<#
.SYNOPSIS
Proves the contracts of the Windows builder and of the Windows package wrapper over stand-ins.
.PARAMETER Source
The folder of the builder scripts.
.PARAMETER Fixture
The folder the stand-ins are made in.
.OUTPUTS
The number of checks that passed.
#>
param([Parameter(Mandatory)] [string] $Source, [Parameter(Mandatory)] [string] $Fixture)
$ErrorActionPreference = 'Stop'
$checks = 0
$saved = @{}
foreach ($name in 'VCToolsRedistDir','VSCMD_ARG_TGT_ARCH','TSDUCK','VCPKG_ROOT','QVN_TSDUCK_FORK_ROOT','QVN_VERSION_SUFFIX','QVN_VERSION_ARGUMENT') {
    $saved[$name] = [Environment]::GetEnvironmentVariable($name)
}
try {
    $layout = Join-Path $Fixture 'windows-builder'
    $ci = Join-Path $layout 'cmake/ci'
    New-Item -ItemType Directory -Path $ci -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $Source 'ci/build-windows.ps1') -Destination $ci
    @'
function Assert-NativeCheckout {}
function Get-VersionSuffix { return [string]$env:QVN_VERSION_SUFFIX }
function Get-WindowsEnvironment {
    [pscustomobject]@{Name='UCRT64';RedistFolder='x64';HostTree='gcc';VcpkgTriplet='x64-windows';MsvcPlatform='x64'}
}
'@ | Set-Content -LiteralPath (Join-Path $layout 'cmake/NativePackageContracts.psm1')
    @'
param([string] $WorkRoot, [string] $Environment)
$env:QVN_TSDUCK_FORK_ROOT = Join-Path $WorkRoot 'tsduck-fork'
$env:VCPKG_ROOT = Join-Path $WorkRoot 'vcpkg'
$env:TSDUCK = Join-Path $WorkRoot 'tsduck-sdk'
'@ | Set-Content -LiteralPath (Join-Path $ci 'windows-dependencies.ps1')
    $msys = Join-Path $layout 'msys'
    New-Item -ItemType Directory -Path (Join-Path $msys 'usr/bin') -Force | Out-Null
    Set-Content -LiteralPath (Join-Path $msys 'usr/bin/bash.exe') ''
    $hostWork = Join-Path $layout 'host-work'
    $inputBase = Join-Path ([IO.Path]::GetPathRoot($Fixture)) ('qvn-native-fixture-' + [Guid]::NewGuid().ToString('N'))
    $env:VCToolsRedistDir = Join-Path $layout 'redist'
    $env:VSCMD_ARG_TGT_ARCH = 'x64'
    $env:QVN_VERSION_SUFFIX = $null
    & {
        function Get-Command {
            param([string] $Name, [string] $CommandType, [string] $ErrorAction)
            if ($Name -in @('cl.exe','ninja.exe')) { return [pscustomobject]@{Source='fixture'} }
            throw 'Unexpected application lookup in the builder fixture'
        }
        $capture = @{ Arguments=@(); Calls=0 }
        function cmake {
            $capture.Arguments = @($args)
            $capture.Calls++
            throw 'fixture configuration captured'
        }
        try {
            & (Join-Path $ci 'build-windows.ps1') -SourceCommit ('a' * 40) -WorkRoot $hostWork -Output (Join-Path $layout 'output') -Msys2Root $msys -DependencyRoot $inputBase
            throw 'The builder did not configure its producer'
        } catch {
            Require ($_.Exception.Message -ceq 'fixture configuration captured') 'The builder failed before its native configuration'
        }
        $position = [Array]::IndexOf($capture.Arguments, '-B')
        Require ($capture.Calls -eq 1 -and $position -ge 0 -and $capture.Arguments[$position + 1] -ceq (Join-Path $hostWork 'msvc')) 'The input script replaced the caller host build root'
        Require ($capture.Arguments -contains "-DVCPKG_INSTALLED_DIR=$(Join-Path $inputBase 'UCRT64/vcpkg_installed')") 'The native configure did not receive the neutral install prefix'
        Require ($env:VCPKG_ROOT -ceq (Join-Path $inputBase 'UCRT64/vcpkg')) 'The dependency checkout escaped its environment root'
        Require (-not (Test-Path -LiteralPath $inputBase)) 'The configuration fixture wrote an external input root'
        Require (($capture.Arguments -contains '-UQVN_VERSION_SUFFIX') -and -not ($capture.Arguments -match '^-DQVN_VERSION_SUFFIX')) 'A build without a suffix kept the suffix of its cached tree'
        $env:QVN_VERSION_SUFFIX = '-rc04'
        try {
            & (Join-Path $ci 'build-windows.ps1') -SourceCommit ('a' * 40) -WorkRoot $hostWork -Output (Join-Path $layout 'output') -Msys2Root $msys -DependencyRoot $inputBase
            throw 'The builder did not configure its producer'
        } catch {
            Require ($_.Exception.Message -ceq 'fixture configuration captured') 'The builder failed before its native configuration with a suffix'
        } finally {
            $env:QVN_VERSION_SUFFIX = $null
        }
        Require (($capture.Arguments -contains '-DQVN_VERSION_SUFFIX=-rc04') -and ($capture.Arguments -notcontains '-UQVN_VERSION_SUFFIX')) 'A build with a suffix did not pass it'
        $msvcWork = Join-Path $hostWork 'msvc'
        New-Item -ItemType Directory -Path $msvcWork -Force | Out-Null
        foreach ($sample in @(@{Prefix='C:\old-private-inputs';Fresh=$true},
            @{Prefix=(Join-Path $inputBase 'UCRT64/vcpkg_installed');Fresh=$false}, @{Prefix='';Fresh=$true})) {
            $rows = @("CMAKE_HOME_DIRECTORY:INTERNAL=$layout")
            if ($sample.Prefix) { $rows += "VCPKG_INSTALLED_DIR:PATH=$($sample.Prefix)" }
            Set-Content -LiteralPath (Join-Path $msvcWork 'CMakeCache.txt') $rows
            $capture.Calls = 0
            try {
                & (Join-Path $ci 'build-windows.ps1') -SourceCommit ('a' * 40) -WorkRoot $hostWork -Output (Join-Path $layout 'output') -Msys2Root $msys -DependencyRoot $inputBase
                throw 'The builder did not configure its producer'
            } catch {
                Require ($_.Exception.Message -ceq 'fixture configuration captured') 'The builder failed while reading its cache'
            }
            Require ($capture.Calls -eq 1 -and ($capture.Arguments -contains '--fresh') -eq $sample.Fresh) 'A changed or missing dependency prefix retained its cached package lookups, or an unchanged prefix discarded them'
        }
        if ($IsWindows) {
            try {
                & (Join-Path $ci 'build-windows.ps1') -SourceCommit ('a' * 40) -WorkRoot $hostWork -Output (Join-Path $layout 'output') -Msys2Root $msys -DependencyRoot (Join-Path $env:USERPROFILE 'private-inputs')
                throw 'The builder accepted a private dependency root'
            } catch {
                Require ($_.Exception.Message -ceq 'The dependency root must be outside user profile folders') 'The builder did not refuse a private dependency root'
            }
        }
    }
    $checks += 4 + [int]$IsWindows
    $checks += 2
    $packageLayout = Join-Path $Fixture 'windows-package-wrapper'
    $packageCi = Join-Path $packageLayout 'cmake/ci'
    New-Item -ItemType Directory -Path $packageCi -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $Source 'ci/package-windows.ps1') -Destination $packageCi
    Copy-Item -LiteralPath (Join-Path $Source 'NativePackageContracts.psm1') -Destination (Join-Path $packageLayout 'cmake')
    @'
param($Rid,$Executable,$Output,$SourceCommit,$RuntimeDirectory,$NamedLicenseDirectory,$BridgeBuild,$Live555Copyright,$WindowsEnvironment,$TsduckForkRoot)
$PSBoundParameters
'@ | Set-Content -LiteralPath (Join-Path $packageLayout 'cmake/PackageNative.ps1')
    $runtime = Join-Path $packageLayout 'runtime/bin'
    $msvc = Join-Path $packageLayout 'msvc'
    $hostBuild = Join-Path $packageLayout 'host'
    $installed = Join-Path $packageLayout 'neutral-installed'
    $redist = Join-Path $packageLayout 'redist'
    New-Item -ItemType Directory -Path $runtime,$msvc,$hostBuild,$installed,(Join-Path $redist 'x64/Microsoft.VC.Fixture.CRT') -Force | Out-Null
    $env:VCToolsRedistDir = $redist
    foreach ($explicit in @($true,$false)) {
        $arguments = @{HostBuild=$hostBuild;MsvcBuild=$msvc;RuntimeBin=$runtime;Output=(Join-Path $packageLayout 'output');SourceCommit=('a' * 40)}
        if ($explicit) { $arguments.VcpkgInstalled=$installed }
        $bound = & (Join-Path $packageCi 'package-windows.ps1') @arguments
        $prefix = if ($explicit) {$installed} else {Join-Path $msvc 'vcpkg_installed'}
        Require ($bound.NamedLicenseDirectory['msvc-openssl'] -ceq (Join-Path $prefix 'x64-windows/share/openssl')) 'The runtime licence used another install prefix'
        Require ($bound.Live555Copyright -ceq (Join-Path $prefix 'x64-windows/share/live555/copyright')) 'The bridge copyright used another install prefix'
        Require ($bound.BridgeBuild -ceq $msvc) 'The license prefix changed bridge provenance'
        $checks++
    }
    return $checks
} finally {
    foreach ($name in $saved.Keys) { [Environment]::SetEnvironmentVariable($name, $saved[$name]) }
}
