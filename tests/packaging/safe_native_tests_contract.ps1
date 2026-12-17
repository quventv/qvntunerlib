<#
.SYNOPSIS
Proves that the safe test runner passes its filter and leaves the multicast cases out.
.PARAMETER Runner
The script of the runner.
.PARAMETER Recorder
A program that records the arguments it is given, in place of ctest.
.PARAMETER Work
A folder where the record is written.
#>
param([Parameter(Mandatory)] [string] $Runner, [Parameter(Mandatory)] [string] $Recorder, [Parameter(Mandatory)] [string] $Work)
$ErrorActionPreference = 'Stop'
# The runner passes its filter and always leaves multicast out.
# A real program records the arguments, as ctest would receive them.
$record = Join-Path $Work ('safe-runner-' + [Guid]::NewGuid().ToString('N') + '.txt')
$previous = $env:QVN_ARGUMENT_RECORD
$env:QVN_ARGUMENT_RECORD = $record
$cases = 0
try {
    $shell = (Get-Process -Id $PID).Path
    foreach ($filter in @('.', 'announcement')) {
        & $shell -NoProfile -File $Runner -CTest $Recorder -Build $Work -Filter $filter | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "The runner ended with $LASTEXITCODE for the filter '$filter'" }
        $arguments = [string[]]@(Get-Content -LiteralPath $record)
        $at = [Array]::IndexOf($arguments, '-LE')
        if ($at -lt 0 -or $at + 1 -ge $arguments.Count -or $arguments[$at + 1] -cne '^multicast$') {
            throw "The runner does not leave out the multicast cases for the filter '$filter': $($arguments -join ' ')"
        }
        $cases++
        $at = [Array]::IndexOf($arguments, '-R')
        if ($at -lt 0 -or $at + 1 -ge $arguments.Count -or $arguments[$at + 1] -cne $filter) {
            throw "The runner does not pass the filter '$filter': $($arguments -join ' ')"
        }
        $cases++
        Remove-Item -LiteralPath $record
    }
    "Safe runner contract: $cases cases passed"
} finally {
    $env:QVN_ARGUMENT_RECORD = $previous
    if (Test-Path -LiteralPath $record) { Remove-Item -LiteralPath $record }
}
