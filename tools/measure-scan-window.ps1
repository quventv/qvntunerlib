<#
.SYNOPSIS
Measures whether the fixed gathering window of a carrier scan suits the carriers of a place.

.DESCRIPTION
Starts the host on a scratch data folder, runs one scan, and reads from the host log the line that every carrier scan of a packet
input tuner (the HDHomeRun and SAT>IP tuners) writes at debug level: what ended the gathering (every programme map found, the window,
or the byte limit), how long it took, how many services were decoded and how many of them had their programme map, and when the
services and the programme maps last grew. The script reports the figures per carrier and in total. It starts nothing else and changes
no setting of the device; close every program that uses the tuner first, the vendor's application and tray service included. Run it on
the antenna and in the place whose carriers are in question.

.PARAMETER Executable
The path of the qvntuner executable. Omit it with -Log to read a log that a run already wrote.

.PARAMETER Device
The device name given to --device.

.PARAMETER Plan
The scan plan, such as europe. Omit it for the plan the device is configured with.

.PARAMETER Token
The bearer token of 16 characters or more that the script gives the host it starts, in QVNTUNER_TOKEN, and sends with its requests. Without one the scan route refuses the request.

.PARAMETER Log
The log file to write, or to read when -Executable is omitted. Defaults to a file in the temporary folder that the script removes after its report; name a file to keep it.

.PARAMETER Window
The gathering window in milliseconds the build under test uses; 4000 in 1.1.0. Only the report depends on it.

.PARAMETER Port
The port the host serves its streams on.

.PARAMETER ApiPort
The port the host serves its interface on.

.PARAMETER ScanLimitSeconds
How long the scan has to end.

.OUTPUTS
A report of the gathering of the carriers, with its percentiles; nothing is returned.

.EXAMPLE
./tools/measure-scan-window.ps1 -Executable ./build/qvntuner.exe -Device "Quven tuner" -Plan europe
#>
[CmdletBinding()]
param(
    [string]$Executable,
    [string]$Device,
    [string]$Plan,
    [string]$Token,
    [string]$Log,
    [int]$Window = 4000,
    [int]$Port = 5104,
    [int]$ApiPort = 5105,
    [int]$ScanLimitSeconds = 3600
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$line = [regex]'A carrier scan ended by (?<end>\w+) after (?<elapsed>\d+) ms: (?<services>\d+) services, (?<mapped>\d+) with a programme map; the first at (?<first>-?\d+) ms, the last change at (?<last>-?\d+) ms; (?<bytes>\d+) bytes\.'

function Get-Percentile {
    <#
    .SYNOPSIS
    Picks a percentile of a series by the nearest rank.

    .PARAMETER Values
    The series.

    .PARAMETER Fraction
    The fraction of the series, from 0 to 1.

    .OUTPUTS
    The value at the rank, or nothing for an empty series.
    #>
    param([double[]]$Values, [double]$Fraction)
    if ($Values.Count -eq 0) { return $null }
    $sorted = $Values | Sort-Object
    $sorted[[Math]::Max(0, [int][Math]::Ceiling($Fraction * $sorted.Count) - 1)]
}

function Invoke-Scan {
    <#
    .SYNOPSIS
    Starts the host, runs one scan and stops the host.

    .PARAMETER Executable
    The path of the qvntuner executable.

    .PARAMETER Device
    The device name.

    .PARAMETER Plan
    The scan plan; empty for the plan of the device.

    .PARAMETER Token
    The bearer token of the host.

    .PARAMETER Log
    The file the host writes its log to.

    .PARAMETER Port
    The port of the streams.

    .PARAMETER ApiPort
    The port of the interface.

    .PARAMETER LimitSeconds
    How long the scan has to end.

    .OUTPUTS
    An object with the seconds, the outcome, the services and the carriers of the scan.
    #>
    param([string]$Executable, [string]$Device, [string]$Plan, [string]$Token, [string]$Log, [int]$Port, [int]$ApiPort, [int]$LimitSeconds)
    $scratch = Join-Path ([IO.Path]::GetTempPath()) ("qvn-scan-window-" + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $scratch | Out-Null
    # Start-Process joins its list with spaces, so an argument with one is quoted here.
    $arguments = @('--device', $Device, '--data', $scratch, '--port', $Port, '--api-port', $ApiPort, '--no-discovery', '--verbose') |
        ForEach-Object { if ("$_" -match '\s') { '"{0}"' -f $_ } else { "$_" } }
    $inherited = $env:QVNTUNER_TOKEN
    if ($Token) { $env:QVNTUNER_TOKEN = $Token }
    try {
        $process = Start-Process -FilePath $Executable -ArgumentList $arguments -RedirectStandardError $Log -PassThru -WindowStyle Hidden
    } finally {
        if ($null -eq $inherited) { Remove-Item Env:\QVNTUNER_TOKEN -ErrorAction SilentlyContinue } else { $env:QVNTUNER_TOKEN = $inherited }
    }
    $headers = if ($Token) { @{ Authorization = "Bearer $Token" } } else { @{} }
    $api = "http://127.0.0.1:$ApiPort/api/v1"
    try {
        $deadline = (Get-Date).AddSeconds(60)
        while ($true) {
            try { Invoke-RestMethod -Uri "$api/health" -TimeoutSec 2 | Out-Null; break } catch { if ((Get-Date) -gt $deadline) { throw "The host did not answer within 60 s." }; Start-Sleep -Milliseconds 500 }
        }
        $body = if ($Plan) { @{ plan = $Plan } | ConvertTo-Json -Compress } else { '{}' }
        $started = Get-Date
        Invoke-RestMethod -Method Post -Uri "$api/scan" -Headers $headers -ContentType 'application/json' -Body $body | Out-Null
        do {
            Start-Sleep -Seconds 2
            $status = Invoke-RestMethod -Uri "$api/scan" -Headers $headers
            Write-Host ("Scan: {0} of {1} carriers, {2} services" -f $status.asked, $status.total, $status.services)
            if (((Get-Date) - $started).TotalSeconds -gt $LimitSeconds) { throw "The scan did not end within $LimitSeconds s." }
        } while ($status.running)
        [pscustomobject]@{ Seconds = [int]((Get-Date) - $started).TotalSeconds; Outcome = $status.outcome; Services = $status.services; Carriers = $status.total }
    } finally {
        if (-not $process.HasExited) { Stop-Process -Id $process.Id -ErrorAction SilentlyContinue }
        # The host holds its data folder and the log until it has ended.
        if (-not $process.WaitForExit(30000)) { Write-Warning "The host did not end within 30 s; its data folder $scratch is left in place." }
        else { Remove-Item -Recurse -Force $scratch -ErrorAction SilentlyContinue }
    }
}

$run = $null
$ownLog = $false
if ($Executable) {
    if (-not $Device) { throw 'Name the device with -Device.' }
    if (-not $Log) {
        $Log = Join-Path ([IO.Path]::GetTempPath()) ("qvn-scan-window-" + [guid]::NewGuid().ToString('N') + ".log")
        $ownLog = $true
    }
    $run = Invoke-Scan -Executable $Executable -Device $Device -Plan $Plan -Token $Token -Log $Log -Port $Port -ApiPort $ApiPort -LimitSeconds $ScanLimitSeconds
} elseif (-not $Log -or -not (Test-Path $Log)) {
    throw 'Give -Executable to run a scan, or -Log with the path of a log to read.'
}

$carriers = foreach ($text in Get-Content -Path $Log) {
    $match = $line.Match($text)
    if ($match.Success) {
        [pscustomobject]@{
            End = $match.Groups['end'].Value; Elapsed = [int]$match.Groups['elapsed'].Value; Services = [int]$match.Groups['services'].Value
            Mapped = [int]$match.Groups['mapped'].Value; First = [int]$match.Groups['first'].Value; Last = [int]$match.Groups['last'].Value
        }
    }
}
$carriers = @($carriers)
if ($carriers.Count -eq 0) { throw "The log $Log holds no carrier scan line: the host must run with --verbose and the tuner must be a packet input tuner." }

$withServices = @($carriers | Where-Object { $_.Services -gt 0 })
$byWindow = @($carriers | Where-Object { $_.End -eq 'window' })
$lateEnough = [int]($Window * 0.75)
$late = @($withServices | Where-Object { $_.Last -ge $lateEnough })
$unmapped = @($withServices | Where-Object { $_.End -eq 'window' -and $_.Mapped -lt $_.Services })

Write-Host ''
if ($run) { Write-Host ("Scan: {0} s, outcome {1}, {2} services on {3} carriers visited." -f $run.Seconds, $run.Outcome, $run.Services, $run.Carriers) }
Write-Host ("Carrier scans read: {0}; with services: {1}; ended by every programme map: {2}; by the window: {3}; by the byte limit: {4}." -f `
    $carriers.Count, $withServices.Count, @($carriers | Where-Object End -eq 'mapped').Count, $byWindow.Count, @($carriers | Where-Object End -eq 'bytes').Count)
Write-Host ''
$rows = foreach ($fraction in 0.5, 0.9, 0.99, 1.0) {
    [pscustomobject]@{
        Percentile = '{0:P0}' -f $fraction
        'Gathering, ms' = Get-Percentile ($carriers.Elapsed) $fraction
        'First services, ms' = Get-Percentile (@($withServices.First)) $fraction
        'Last change, ms' = Get-Percentile (@($withServices.Last)) $fraction
    }
}
$rows | Format-Table -AutoSize
Write-Host ("Carriers whose services last changed at {0} ms or later (three quarters of the {1} ms window): {2} of {3}." -f $lateEnough, $Window, $late.Count, $withServices.Count)
Write-Host ("Carriers that ended by the window with a service lacking its programme map: {0}." -f $unmapped.Count)
Write-Host ("Time the window cost in carriers that never mapped every service: {0} ms in all." -f (($byWindow | Measure-Object -Property Elapsed -Sum).Sum))
if ($ownLog) { Remove-Item -Force $Log -ErrorAction SilentlyContinue }
