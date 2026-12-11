param([Parameter(Mandatory)] [string] $CTest, [Parameter(Mandatory)] [string] $Build, [string] $Filter = '.')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'NoNativeDialogs.ps1')
$absolute = (Get-Command $CTest -CommandType Application).Source
if ($IsWindows) { $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot" }
# The cases labelled multicast join a group on the network of the machine, so they never run here.
& $absolute --test-dir $Build --output-on-failure --timeout 90 --parallel -R $Filter -LE multicast
exit $LASTEXITCODE
