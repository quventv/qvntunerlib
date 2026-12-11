param([Parameter(Mandatory)] [string] $Runner, [Parameter(Mandatory)] [string] $Work)
$ErrorActionPreference = 'Stop'
# The runner passes its filter and always leaves multicast out.
$folder = Join-Path $Work ('safe-runner-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $folder | Out-Null
try {
    $record = Join-Path $folder 'arguments.txt'
    if ($IsWindows) {
        $ctest = Join-Path $folder 'ctest.cmd'
        # Inside quotes cmd keeps a caret; set prints the line as it is.
        Set-Content -LiteralPath $ctest -Value "@set `"arguments=%*`"`r`n@set arguments> `"$record`""
    } else {
        $ctest = Join-Path $folder 'ctest'
        Set-Content -LiteralPath $ctest -Value "#!/bin/sh`nprintf '%s\n' `"`$@`" > '$record'"
        & chmod +x $ctest
    }
    $shell = (Get-Process -Id $PID).Path
    foreach ($filter in @('.', 'announcement')) {
        & $shell -NoProfile -File $Runner -CTest $ctest -Build $folder -Filter $filter | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "The runner ended with $LASTEXITCODE for the filter '$filter'" }
        $arguments = @((Get-Content -LiteralPath $record -Raw).Trim() -replace '^arguments=', '' -split '\s+')
        $at = [Array]::IndexOf($arguments, '-LE')
        if ($at -lt 0 -or $at + 1 -ge $arguments.Count -or $arguments[$at + 1] -cne '^multicast$') {
            throw "The runner does not leave out the multicast cases for the filter '$filter': $($arguments -join ' ')"
        }
        $at = [Array]::IndexOf($arguments, '-R')
        if ($at -lt 0 -or $at + 1 -ge $arguments.Count -or $arguments[$at + 1] -cne $filter) {
            throw "The runner does not pass the filter '$filter': $($arguments -join ' ')"
        }
        Remove-Item -LiteralPath $record
    }
    'Safe runner contract: 4 cases passed'
} finally {
    Remove-Item -LiteralPath $folder -Recurse -Force
}
