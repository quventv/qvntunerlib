#Requires -Version 7.4
<#
.SYNOPSIS
Measures the processor time an idle host spends on the events watcher, against the same host with no subscriber.

.DESCRIPTION
Starts the host as a child of this script on loopback with free ports, optionally scans so that the session holds a line-up, then
samples the processor time of the host process in three phases of equal length: no subscriber, N event streams connected and idle,
no subscriber again. The cost of the watcher is the second phase minus the mean of the other two, in percent of one core. The
two baselines also give the noise of the measurement. Nothing listens beyond 127.0.0.1 and nothing is sent but loopback requests.

.PARAMETER HostPath
Path of the qvntuner executable.

.PARAMETER HostArguments
Further arguments for the host: backend, device, plan or carriers, for example --backend tsduck --plan dvbt-it.

.PARAMETER Data
Data folder for the host. Default is a new temporary folder removed at the end. A folder that holds a restored line-up makes the
readings as large as a real session's; the host may write to it.

.PARAMETER Subscribers
Number of event streams held open during the second phase.

.PARAMETER Seconds
Length of each measured phase.

.PARAMETER WarmSeconds
Wait after the streams connect, and after they close, before a phase is measured.

.PARAMETER TargetPercent
The cost that passes, in percent of one core.

.PARAMETER Scan
Starts a scan first and waits for it, so that the session holds a line-up and the tuner has been used.

.PARAMETER ReadyTimeoutSeconds
How long the host has to announce that it serves.

.PARAMETER ScanTimeoutSeconds
How long a scan has to end.

.OUTPUTS
A table of the phases and the verdict; the exit code is 0 when the cost is below the target, 1 when it is not, 2 when the
measurement could not be made.

.EXAMPLE
./tools/measure-event-idle-cost.ps1 -HostPath .\build\qvntuner.exe -HostArguments '--backend','tsduck' -Scan -Subscribers 2
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string]$HostPath,
    [string[]]$HostArguments = @(),
    [string]$Data,
    [ValidateRange(1, 64)] [int]$Subscribers = 1,
    [ValidateRange(10, 3600)] [int]$Seconds = 60,
    [ValidateRange(1, 300)] [int]$WarmSeconds = 10,
    [double]$TargetPercent = 1.0,
    [switch]$Scan,
    [ValidateRange(5, 600)] [int]$ReadyTimeoutSeconds = 120,
    [ValidateRange(10, 7200)] [int]$ScanTimeoutSeconds = 900
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# Seconds between keep-alives of an event stream.
$keepAliveSeconds = 15
$perThread = $IsWindows
$alphabet = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789'

function Format-Argument {
    <#
    .SYNOPSIS
    Quotes one argument for a process command line.

    .PARAMETER Text
    The argument.

    .OUTPUTS
    The argument, quoted when it holds a space or a quotation mark.
    #>
    param([string]$Text)
    if ($Text -notmatch '[\s"]' -and $Text -ne '') { return $Text }
    $escaped = $Text -replace '(\\*)"', '$1$1\"' -replace '(\\+)$', '$1$1'
    return '"' + $escaped + '"'
}

function Get-Sample {
    <#
    .SYNOPSIS
    Reads the processor time, the threads and the memory of the host.

    .PARAMETER Process
    The host process.

    .OUTPUTS
    An object with the processor seconds, the seconds of each thread, the working set and the thread count.
    #>
    param([System.Diagnostics.Process]$Process)
    $Process.Refresh()
    $threads = @{}
    if ($perThread) {
        foreach ($thread in $Process.Threads) {
            try { $threads[$thread.Id] = $thread.TotalProcessorTime.TotalSeconds } catch { continue }
        }
    }
    [pscustomobject]@{ Cpu = $Process.TotalProcessorTime.TotalSeconds; Threads = $threads; Memory = $Process.WorkingSet64; ThreadCount = $Process.Threads.Count }
}

function Measure-Phase {
    <#
    .SYNOPSIS
    Samples the host before and after a wait and reports the cost of the phase.

    .PARAMETER Process
    The host process.

    .PARAMETER Name
    The name of the phase.

    .PARAMETER Length
    The seconds to wait between the samples.

    .OUTPUTS
    An object with the phase, the seconds, the percent of one core, the threads, the memory and the busiest threads.
    #>
    param([System.Diagnostics.Process]$Process, [string]$Name, [int]$Length)
    $before = Get-Sample $Process
    $clock = [System.Diagnostics.Stopwatch]::StartNew()
    Start-Sleep -Seconds $Length
    $after = Get-Sample $Process
    $elapsed = $clock.Elapsed.TotalSeconds
    $busiest = $after.Threads.GetEnumerator() |
        ForEach-Object { [pscustomobject]@{ Thread = $_.Key; Percent = (($_.Value - $(if ($before.Threads.ContainsKey($_.Key)) { $before.Threads[$_.Key] } else { 0 })) / $elapsed * 100) } } |
        Sort-Object Percent -Descending | Select-Object -First 3
    [pscustomobject]@{
        Phase = $Name
        Seconds = [math]::Round($elapsed, 1)
        CorePercent = [math]::Round(($after.Cpu - $before.Cpu) / $elapsed * 100, 3)
        Threads = $after.ThreadCount
        MemoryMB = [math]::Round($after.Memory / 1MB, 1)
        Busiest = if ($perThread) { ($busiest | ForEach-Object { '{0}:{1:N2}%' -f $_.Thread, $_.Percent }) -join ' ' } else { 'not measured' }
    }
}

function Read-Ready {
    <#
    .SYNOPSIS
    Waits for the line in which the host announces that it serves.

    .PARAMETER Process
    The host process.

    .PARAMETER OutputFile
    The file the host writes its output to.

    .PARAMETER ErrorFile
    The file the host writes its errors to.

    .PARAMETER Timeout
    The seconds to wait.

    .OUTPUTS
    The announcement, read from its JSON.
    #>
    param([System.Diagnostics.Process]$Process, [string]$OutputFile, [string]$ErrorFile, [int]$Timeout)
    $deadline = [datetime]::UtcNow.AddSeconds($Timeout)
    while ([datetime]::UtcNow -lt $deadline) {
        if (Test-Path -LiteralPath $OutputFile) {
            foreach ($line in Get-Content -LiteralPath $OutputFile) {
                if ($line -match '"ready"\s*:\s*true') { return ($line | ConvertFrom-Json) }
            }
        }
        if ($Process.HasExited) {
            $said = if (Test-Path -LiteralPath $ErrorFile) { (Get-Content -LiteralPath $ErrorFile -Tail 5) -join ' | ' } else { '' }
            throw "The host ended with code $($Process.ExitCode) before it served. $said"
        }
        Start-Sleep -Milliseconds 250
    }
    throw "The host did not announce that it serves within $Timeout seconds."
}

function Wait-ScanEnd {
    <#
    .SYNOPSIS
    Starts a scan and waits until it ends.

    .PARAMETER Client
    The client that carries the token.

    .PARAMETER Api
    The base address of the interface.

    .PARAMETER Timeout
    The seconds to wait.

    .OUTPUTS
    The status of the scan once it no longer runs.
    #>
    param([System.Net.Http.HttpClient]$Client, [string]$Api, [int]$Timeout)
    $deadline = [datetime]::UtcNow.AddSeconds($Timeout)
    $none = [System.Net.Http.StringContent]::new('', [System.Text.Encoding]::UTF8, 'application/json')
    $started = $Client.PostAsync("$Api/scan", $none).GetAwaiter().GetResult()
    if (-not $started.IsSuccessStatusCode) { throw "The scan was refused with HTTP $([int]$started.StatusCode)." }
    while ([datetime]::UtcNow -lt $deadline) {
        $status = $Client.GetStringAsync("$Api/scan").GetAwaiter().GetResult() | ConvertFrom-Json
        if (-not $status.running) { return $status }
        Start-Sleep -Seconds 2
    }
    throw "The scan did not end within $Timeout seconds."
}

function Open-EventStream {
    <#
    .SYNOPSIS
    Opens one stream of events and reads its greeting.

    .PARAMETER Client
    The client that has no timeout.

    .PARAMETER Api
    The base address of the interface.

    .OUTPUTS
    An object with the response and the stream, both to be disposed.
    #>
    param([System.Net.Http.HttpClient]$Client, [string]$Api)
    $request = [System.Net.Http.HttpRequestMessage]::new([System.Net.Http.HttpMethod]::Get, "$Api/events")
    $request.Headers.Accept.ParseAdd('text/event-stream')
    $response = $Client.SendAsync($request, [System.Net.Http.HttpCompletionOption]::ResponseHeadersRead).GetAwaiter().GetResult()
    if (-not $response.IsSuccessStatusCode) { throw "The events were refused with HTTP $([int]$response.StatusCode)." }
    $stream = $response.Content.ReadAsStream()
    $buffer = [byte[]]::new(256)
    $read = $stream.ReadAsync($buffer, 0, $buffer.Length).GetAwaiter().GetResult()
    if (-not [System.Text.Encoding]::UTF8.GetString($buffer, 0, $read).StartsWith('event: open')) { throw 'The stream of events did not open with its greeting.' }
    [pscustomobject]@{ Response = $response; Stream = $stream }
}

$work = Join-Path ([System.IO.Path]::GetTempPath()) ('qvntuner-idle-' + [guid]::NewGuid().ToString('N'))
$dataFolder = if ($Data) { $Data } else { Join-Path $work 'data' }
$outputFile = Join-Path $work 'host.out'
$errorFile = Join-Path $work 'host.err'
$process = $null
$timed = $null
$events = $null
$streams = @()
$exit = 2
try {
    if (-not (Test-Path -LiteralPath $HostPath -PathType Leaf)) { throw "No host at $HostPath." }
    New-Item -ItemType Directory -Path $work | Out-Null
    if (-not (Test-Path -LiteralPath $dataFolder)) { New-Item -ItemType Directory -Path $dataFolder | Out-Null }
    $token = [System.Security.Cryptography.RandomNumberGenerator]::GetString($alphabet, 32)
    $arguments = (@('--child', $PID, '--data', $dataFolder) + $HostArguments | ForEach-Object { Format-Argument ([string]$_) }) -join ' '
    if (-not $perThread) { Write-Host 'The processor time of each thread is read on Windows only; the busiest threads are not listed.' }
    $env:QVNTUNER_TOKEN = $token
    try {
        $process = Start-Process -FilePath $HostPath -ArgumentList $arguments -PassThru -WindowStyle Hidden `
            -RedirectStandardOutput $outputFile -RedirectStandardError $errorFile
    } finally {
        Remove-Item Env:\QVNTUNER_TOKEN -ErrorAction SilentlyContinue
    }
    $ready = Read-Ready -Process $process -OutputFile $outputFile -ErrorFile $errorFile -Timeout $ReadyTimeoutSeconds
    $api = "http://127.0.0.1:$($ready.apiPort)/api/v1"
    Write-Host "Host $($process.Id) serves on 127.0.0.1:$($ready.apiPort)."

    $timed = [System.Net.Http.HttpClient]::new()
    $timed.Timeout = [TimeSpan]::FromSeconds(30)
    $timed.DefaultRequestHeaders.Authorization = [System.Net.Http.Headers.AuthenticationHeaderValue]::new('Bearer', $token)
    $events = [System.Net.Http.HttpClient]::new()
    $events.Timeout = [System.Threading.Timeout]::InfiniteTimeSpan
    $events.DefaultRequestHeaders.Authorization = $timed.DefaultRequestHeaders.Authorization

    if ($Scan) {
        Write-Host 'Scanning...'
        $scanned = Wait-ScanEnd -Client $timed -Api $api -Timeout $ScanTimeoutSeconds
        Write-Host "Scan ended: $($scanned | ConvertTo-Json -Compress)"
    }
    Write-Host "Settling for $WarmSeconds s."
    Start-Sleep -Seconds $WarmSeconds

    $first = Measure-Phase -Process $process -Name 'no subscriber' -Length $Seconds

    for ($each = 0; $each -lt $Subscribers; ++$each) { $streams += Open-EventStream -Client $events -Api $api }
    Write-Host "$Subscribers stream(s) connected; warming for $WarmSeconds s."
    Start-Sleep -Seconds $WarmSeconds
    $listening = Measure-Phase -Process $process -Name "$Subscribers subscriber(s) idle" -Length $Seconds

    foreach ($stream in $streams) { $stream.Response.Dispose() }
    $streams = @()
    $quiet = $keepAliveSeconds + $WarmSeconds
    Write-Host "Streams closed; waiting $quiet s for the host to notice."
    Start-Sleep -Seconds $quiet
    $last = Measure-Phase -Process $process -Name 'no subscriber again' -Length $Seconds

    $baseline = ($first.CorePercent + $last.CorePercent) / 2
    $noise = [math]::Abs($first.CorePercent - $last.CorePercent)
    $cost = [math]::Round($listening.CorePercent - $baseline, 3)
    @($first, $listening, $last) | Format-Table Phase, Seconds, CorePercent, Threads, MemoryMB, Busiest -AutoSize -Wrap | Out-String | Write-Host
    $verdict = if ($cost -lt $TargetPercent) { 'PASS' } else { 'FAIL' }
    Write-Host ("Cost of {0} listening subscriber(s): {1:N3} % of one core (target below {2:N3} %); noise between the baselines {3:N3} %. {4}" -f $Subscribers, $cost, $TargetPercent, $noise, $verdict)
    if ($noise -ge [math]::Max($TargetPercent / 2, 0.1)) { Write-Host 'The baselines differ by more than half the target: repeat the run on a quieter machine.' }
    $exit = if ($verdict -eq 'PASS') { 0 } else { 1 }
} catch {
    Write-Host "The measurement could not be made: $($_.Exception.Message)"
    $exit = 2
} finally {
    foreach ($stream in $streams) { $stream.Response.Dispose() }
    if ($events) { $events.Dispose() }
    if ($timed) { $timed.Dispose() }
    if ($process -and -not $process.HasExited) {
        $process.Kill($true)
        $process.WaitForExit(10000) | Out-Null
    }
    if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue }
}
exit $exit
