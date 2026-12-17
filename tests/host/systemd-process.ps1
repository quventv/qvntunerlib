param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $Tsp,
    [Parameter(Mandatory)] [string] $Table,
    [string] $Work = [IO.Path]::GetTempPath()
)
$ErrorActionPreference = 'Stop'
if (-not $IsLinux) { throw 'This fixture requires Linux systemd notification semantics' }
$workParent = [IO.Path]::TrimEndingDirectorySeparator((Resolve-Path -LiteralPath $Work).Path)
$Work = Join-Path $workParent ([Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $Work | Out-Null
$process = $null; $child = $null; $readonlyHost = $null
$restoredConsole = $null; $emptyConsole = $null
$socket = $null; $readonlySocket = $null
$socketPath = $null; $readonlySocketPath = $null
try {
    $recording = Join-Path $Work 'fixture.ts'
    & $Tsp --bitrate 1000000 -I null 2000 -P inject $Table --pid 0x0011 --inter-packet 50 --stuffing -O file $recording
    if ($LASTEXITCODE -ne 0) { throw 'Cannot generate SDT fixture' }
    $data = Join-Path $Work 'data'
    $gate = Join-Path $Work 'gate.ts'
    & mkfifo $gate
    if ($LASTEXITCODE -ne 0) { throw 'Cannot create FIFO fixture' }
    # A guide with a future event keeps the first guide refresh from taking the tuner once the scan ends, so the
    # signal slot is clear when the scan is, however slowly the host runs.
    $futureEvent = '{"network":8572,"transport":1,"service":1,"event":7,"starts":4102444800,"lasts":1800,"title":"Titolo","description":"","details":{"extendedDescription":"","content":[],"ratings":[],"components":[]}}'
    New-Item -ItemType Directory -Path $data | Out-Null
    [IO.File]::WriteAllText((Join-Path $data 'guide.json'), ('{"version":1,"savedAt":0,"events":[' + $futureEvent + ']}'))
    # Nonblocking writer proves the scan reached its first tuner read.
    Add-Type -TypeDefinition @"
    using System;
    using System.Runtime.InteropServices;
    public static class FixtureFifo {
        [DllImport("libc", SetLastError=true)] public static extern int open(string path, int flags);
        [DllImport("libc", SetLastError=true)] public static extern nint write(int fd, byte[] bytes, nuint count);
        [DllImport("libc")] public static extern int close(int fd);
        [DllImport("libc", SetLastError=true)] public static extern int kill(int pid, int signal);
    }
"@
    $socketPath = Join-Path '/tmp' ('qvntuner-notify-' + [Guid]::NewGuid().ToString('N'))
    $socket = [Net.Sockets.Socket]::new([Net.Sockets.AddressFamily]::Unix, [Net.Sockets.SocketType]::Dgram, [Net.Sockets.ProtocolType]::Unspecified)
    $socket.Bind([Net.Sockets.UnixDomainSocketEndPoint]::new($socketPath))
    $socket.ReceiveTimeout = 10000
    <#
    .SYNOPSIS
    Finds a TCP port nobody listens on.
    .OUTPUTS
    The port.
    #>
    function Get-FreePort {
        $listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
        try { $listener.Start(); return $listener.LocalEndpoint.Port } finally { $listener.Stop() }
    }
    $devicePort = Get-FreePort
    $apiPort = Get-FreePort
    while ($apiPort -eq $devicePort) { $apiPort = Get-FreePort }
    $info = [Diagnostics.ProcessStartInfo]::new($Executable)
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.Environment['NOTIFY_SOCKET'] = $socketPath
    foreach ($arg in @('--service', '--emulate', $gate, '--port', "$devicePort", '--api-port', "$apiPort", '--guide-seconds', '0', '--data', $data)) { $info.ArgumentList.Add($arg) }
    $process = [Diagnostics.Process]::Start($info)
    $stdoutTask = $process.StandardOutput.ReadToEndAsync()
    $stderrTask = $process.StandardError.ReadToEndAsync()
    $writer = -1
    try {
        $bytes = [byte[]]::new(64)
        $read = $socket.Receive($bytes)
        if ([Text.Encoding]::ASCII.GetString($bytes, 0, $read) -ne 'READY=1') { throw 'No systemd readiness notice' }
        $health = Invoke-RestMethod "http://127.0.0.1:$apiPort/api/v1/health" -TimeoutSec 3
        if ($health.status -ne 'ok' -or $health.api -ne 1) { throw 'Health not ready' }
        $empty = Invoke-RestMethod "http://127.0.0.1:$apiPort/api/v1/lineup" -TimeoutSec 3
        if (@($empty).Count -ne 0) { throw 'Unexpected lineup before initial scan' }
        $deadline = [DateTime]::UtcNow.AddSeconds(5)
        while ($writer -lt 0 -and [DateTime]::UtcNow -lt $deadline) {
            $writer = [FixtureFifo]::open($gate, 1 -bor 2048)
            if ($writer -lt 0) { Start-Sleep -Milliseconds 50 }
        }
        if ($writer -lt 0) { throw 'Initial scan never opened its tuner' }
        $running = Invoke-RestMethod "http://127.0.0.1:$apiPort/api/v1/scan" -TimeoutSec 3
        if (-not $running.running -or $running.generation -ne 1) { throw 'Initial generation was not committed before tuning' }
        # Separate the tune and service-read FIFO gates.
        [IO.File]::Move($gate, (Join-Path $Work 'opened-gate.ts'))
        & mkfifo $gate
        if ($LASTEXITCODE -ne 0) { throw 'Cannot create service-read FIFO' }
        $packets = [IO.File]::ReadAllBytes($recording)
        $packetPair = [byte[]]$packets[0..375]
        if ([FixtureFifo]::write($writer, $packetPair, 376) -ne 376) { throw 'Cannot release tuner gate' }
        $null = [FixtureFifo]::close($writer); $writer = -1
        $deadline = [DateTime]::UtcNow.AddSeconds(5)
        while ($writer -lt 0 -and [DateTime]::UtcNow -lt $deadline) {
            $writer = [FixtureFifo]::open($gate, 1 -bor 2048)
            if ($writer -lt 0) { Start-Sleep -Milliseconds 50 }
        }
        if ($writer -lt 0) { throw 'Scan never started reading the services' }
        $reading = [object[]](Invoke-RestMethod "http://127.0.0.1:$apiPort/api/v1/signal" -TimeoutSec 3)
        if (-not $reading[0].open -or -not $reading[0].locked) { throw 'Emulated scan did not publish its active lock' }
        [IO.File]::Move($gate, (Join-Path $Work 'opened-read-gate.ts'))
        [IO.File]::Copy($recording, $gate)
        $offset = 0
        $deadline = [DateTime]::UtcNow.AddSeconds(5)
        while ($offset -lt $packets.Length -and [DateTime]::UtcNow -lt $deadline) {
            $length = [Math]::Min(4096, $packets.Length - $offset)
            $chunk = [byte[]]::new($length)
            [Array]::Copy($packets, $offset, $chunk, 0, $length)
            $written = [FixtureFifo]::write($writer, $chunk, [UIntPtr]::new([uint32]$length))
            if ($written -gt 0) { $offset += [int]$written; continue }
            $errno = [Runtime.InteropServices.Marshal]::GetLastWin32Error()
            if ($errno -eq 32) { break }
            if ($errno -ne 11) { throw "Cannot write recording to service gate: $errno" }
            Start-Sleep -Milliseconds 10
        }
        $null = [FixtureFifo]::close($writer); $writer = -1
        $deadline = [DateTime]::UtcNow.AddSeconds(10)
        $completed = $false
        while ([DateTime]::UtcNow -lt $deadline) {
            $scan = Invoke-RestMethod "http://127.0.0.1:$apiPort/api/v1/scan" -TimeoutSec 3
            if (-not $scan.running -and $scan.outcome -eq 'completed') { $completed = $true; break }
            Start-Sleep -Milliseconds 50
        }
        if (-not $completed -or $scan.generation -ne 1) { throw 'Startup scan did not complete at generation one' }
        $idle = [object[]](Invoke-RestMethod "http://127.0.0.1:$apiPort/api/v1/signal" -TimeoutSec 3)
        if ($idle[0].open) { throw 'Completed scan did not clear its signal slot' }
        $lineup = Invoke-RestMethod "http://127.0.0.1:$apiPort/api/v1/lineup" -TimeoutSec 3
        if (@($lineup).Count -eq 0) { throw 'Startup scan did not replace lineup' }
        if ([FixtureFifo]::kill($process.Id, 15) -ne 0 -or -not $process.WaitForExit(5000) -or $process.ExitCode -ne 0) { throw 'Service failed graceful SIGTERM' }
        $read = $socket.Receive($bytes)
        if ([Text.Encoding]::ASCII.GetString($bytes, 0, $read) -ne 'STOPPING=1') { throw 'No systemd stopping notice' }
        if ($stdoutTask.GetAwaiter().GetResult().Length -ne 0) { throw 'Service emitted stdout' }
        Write-Output 'Systemd fixture: READY and health before an initial scan; blocked FIFO released; scan completed; SIGTERM and STOPPING within five seconds.'
    } finally {
        if ($writer -ge 0) { $null = [FixtureFifo]::close($writer) }
        if (-not $process.HasExited) { $process.Kill(); $process.WaitForExit(1000) | Out-Null }
        $socket.Dispose()
        $stderrTask.WaitAsync([TimeSpan]::FromSeconds(2)).GetAwaiter().GetResult() | Set-Content -LiteralPath (Join-Path $Work 'service.log')
    }

    $persisted = Join-Path $data 'lineup.json'
    if (-not (Test-Path -LiteralPath $persisted)) { throw 'Completed scan did not persist a snapshot' }
    $childInfo = [Diagnostics.ProcessStartInfo]::new($Executable)
    $childInfo.UseShellExecute = $false
    $childInfo.RedirectStandardOutput = $true
    $childInfo.RedirectStandardError = $true
    $childToken = [Convert]::ToHexString([Security.Cryptography.RandomNumberGenerator]::GetBytes(32))
    $childInfo.Environment['QVNTUNER_TOKEN'] = $childToken
    foreach ($arg in @('--child', "$PID", '--emulate', $gate, '--data', $data)) { $childInfo.ArgumentList.Add($arg) }
    $child = [Diagnostics.Process]::Start($childInfo)
    $childErrors = $child.StandardError.ReadToEndAsync()
    try {
        $readyTask = $child.StandardOutput.ReadLineAsync()
        if (-not $readyTask.Wait(5000)) { throw 'Restored child did not become ready' }
        $ready = $readyTask.GetAwaiter().GetResult() | ConvertFrom-Json
        $health = Invoke-RestMethod "http://127.0.0.1:$($ready.apiPort)/api/v1/health" -TimeoutSec 3
        if ($health.lineup -ne 'restored') { throw "Child did not restore lineup: $($health.lineup)" }
        $restored = Invoke-RestMethod "http://127.0.0.1:$($ready.apiPort)/api/v1/lineup" -TimeoutSec 3
        if (@($restored).Count -eq 0) { throw 'Restored lineup is empty' }
        $scan = Invoke-RestMethod "http://127.0.0.1:$($ready.apiPort)/api/v1/scan" -TimeoutSec 3
        if ($scan.generation -ne 1 -or $scan.running) { throw 'Restart did not restore the generation without scanning' }
        $null = Invoke-RestMethod "http://127.0.0.1:$($ready.apiPort)/api/v1/scan" -Method Post -Headers @{Authorization="Bearer $childToken"} -TimeoutSec 3
        $deadline = [DateTime]::UtcNow.AddSeconds(10)
        do {
            $scan = Invoke-RestMethod "http://127.0.0.1:$($ready.apiPort)/api/v1/scan" -TimeoutSec 3
            if (-not $scan.running) { break }
            Start-Sleep -Milliseconds 50
        } while ([DateTime]::UtcNow -lt $deadline)
        if ($scan.running -or $scan.outcome -ne 'completed' -or $scan.generation -ne 2) { throw 'Restarted child did not advance to generation two' }
        if ([FixtureFifo]::kill($child.Id, 15) -ne 0 -or -not $child.WaitForExit(5000) -or $child.ExitCode -ne 0) { throw 'Restored child did not stop' }
        if ($child.StandardOutput.ReadToEnd().Length -ne 0) { throw 'Restored child emitted extra stdout' }
    } finally {
        if (-not $child.HasExited) { $child.Kill(); $child.WaitForExit(1000) | Out-Null }
        $childErrors.WaitAsync([TimeSpan]::FromSeconds(2)).GetAwaiter().GetResult() | Set-Content -LiteralPath (Join-Path $Work 'restored-child.log')
    }
    Write-Output 'Restart fixture: restored lineup and generation one before readiness; explicit scan advanced to generation two.'
    <#
    .SYNOPSIS
    Tells whether a process is alive and not a zombie.
    .PARAMETER Id
    The identifier of the process.
    .OUTPUTS
    True when it is running; otherwise false.
    #>
    function Test-Running([int] $Id) {
        $stat = "/proc/$Id/stat"
        if (-not (Test-Path -LiteralPath $stat)) { return $false }
        return (((Get-Content -LiteralPath $stat -ErrorAction SilentlyContinue) -split ' ')[2]) -ne 'Z'
    }
    # The shell is the parent the child names; killing it must end the child.
    $orphanInfo = [Diagnostics.ProcessStartInfo]::new('/bin/sh')
    $orphanInfo.UseShellExecute = $false
    $orphanInfo.RedirectStandardOutput = $true
    $orphanInfo.RedirectStandardError = $true
    $orphanInfo.Environment['QVNTUNER_TOKEN'] = $childToken
    foreach ($arg in @('-c', '"$0" --child $$ --emulate "$1" --data "$2" & echo "child-pid=$!" >&2; wait', $Executable, $gate, $data)) { $orphanInfo.ArgumentList.Add($arg) }
    $orphanShell = $null; $orphanPid = 0
    try {
        $orphanShell = [Diagnostics.Process]::Start($orphanInfo)
        $readyTask = $orphanShell.StandardOutput.ReadLineAsync()
        $lineTask = $orphanShell.StandardError.ReadLineAsync()
        $deadline = [DateTime]::UtcNow.AddSeconds(5)
        while ($orphanPid -eq 0 -and [DateTime]::UtcNow -lt $deadline) {
            if (-not $lineTask.Wait(200)) { continue }
            $line = $lineTask.GetAwaiter().GetResult()
            if ($null -eq $line) { break }
            if ($line -match '^child-pid=(\d+)$') { $orphanPid = [int]$Matches[1] } else { $lineTask = $orphanShell.StandardError.ReadLineAsync() }
        }
        if ($orphanPid -eq 0) { throw 'The shell did not name its child' }
        if (-not $readyTask.Wait(5000) -or -not ($readyTask.GetAwaiter().GetResult() | ConvertFrom-Json).ready) { throw 'The child of the shell did not become ready' }
        if ([FixtureFifo]::kill($orphanShell.Id, 9) -ne 0) { throw 'Cannot end the parent of the child' }
        $deadline = [DateTime]::UtcNow.AddSeconds(10)
        while ((Test-Running $orphanPid) -and [DateTime]::UtcNow -lt $deadline) { Start-Sleep -Milliseconds 100 }
        if (Test-Running $orphanPid) { throw 'A child whose parent was killed did not end' }
        Write-Output 'Orphan fixture: a child whose parent was killed ended by itself.'
    } finally {
        if ($orphanPid -ne 0 -and (Test-Running $orphanPid)) { $null = [FixtureFifo]::kill($orphanPid, 9) }
        if ($orphanShell) {
            if (-not $orphanShell.HasExited) { $orphanShell.Kill() }
            $orphanShell.Dispose()
        }
    }
    # The same guide keeps the first guide refresh from starting, so the persistence refusal is the only one the host can meet.
    [IO.File]::WriteAllText((Join-Path $data 'guide.json'), ('{"version":1,"savedAt":0,"events":[' + $futureEvent + ']}'))
    $oldBytes = [IO.File]::ReadAllBytes($persisted)
    if ((& id -u) -ne '0') {
        $originalMode = [IO.File]::GetUnixFileMode($data)
        [IO.File]::SetUnixFileMode($data, [IO.UnixFileMode]::UserRead -bor [IO.UnixFileMode]::UserExecute)
        $readonlySocketPath = Join-Path '/tmp' ('qvntuner-notify-' + [Guid]::NewGuid().ToString('N'))
        $readonlySocket = [Net.Sockets.Socket]::new([Net.Sockets.AddressFamily]::Unix, [Net.Sockets.SocketType]::Dgram, [Net.Sockets.ProtocolType]::Unspecified)
        $readonlySocket.Bind([Net.Sockets.UnixDomainSocketEndPoint]::new($readonlySocketPath))
        $readonlySocket.ReceiveTimeout = 10000
        $info.Environment['NOTIFY_SOCKET'] = $readonlySocketPath
        $readonlyToken = [Guid]::NewGuid().ToString('N')
        $info.Environment['QVNTUNER_TOKEN'] = $readonlyToken
        $readonlyHost = [Diagnostics.Process]::Start($info)
        $readonlyOut = $readonlyHost.StandardOutput.ReadToEndAsync()
        $readonlyErr = $readonlyHost.StandardError.ReadToEndAsync()
        try {
            $read = $readonlySocket.Receive($bytes)
            if ([Text.Encoding]::ASCII.GetString($bytes, 0, $read) -ne 'READY=1') { throw 'Read-only data host not ready' }
            $refused = Invoke-WebRequest "http://127.0.0.1:$apiPort/api/v1/scan" -Method Post -Headers @{Authorization="Bearer $readonlyToken"} -SkipHttpErrorCheck -TimeoutSec 3
            if ($refused.StatusCode -ne 503 -or ($refused.Content | ConvertFrom-Json).code -ne 'scan.persistence_refused') { throw 'Read-only storage did not refuse scan start' }
            $scan = Invoke-RestMethod "http://127.0.0.1:$apiPort/api/v1/scan" -TimeoutSec 3
            if ($scan.running -or $scan.generation -ne 2) { throw 'Refused start changed the generation' }
            $health = Invoke-RestMethod "http://127.0.0.1:$apiPort/api/v1/health" -TimeoutSec 3
            if ($health.lineup -ne 'restored' -or $health.scanRefusal -ne 'scan.persistence_refused') { throw 'Read-only host did not retain lineup and name the refusal' }
            if ([Convert]::ToBase64String($oldBytes) -ne [Convert]::ToBase64String([IO.File]::ReadAllBytes($persisted))) { throw 'Read-only snapshot changed' }
            if ([FixtureFifo]::kill($readonlyHost.Id, 15) -ne 0 -or -not $readonlyHost.WaitForExit(5000) -or $readonlyHost.ExitCode -ne 0) { throw 'Read-only host failed shutdown' }
            $warningText = $readonlyErr.GetAwaiter().GetResult()
            if (@($warningText -split '\r?\n' | Where-Object { $_ -match '\[warning\].*Lineup snapshot could not persist the next scan generation' }).Count -ne 1) { throw 'Expected exactly one generation-refusal Warning' }
            Write-Output 'Read-only service data: scan refused, previous generation and mapping unchanged, one persistence Warning, orderly stop.'
        } finally {
            if (-not $readonlyHost.HasExited) { $readonlyHost.Kill(); $readonlyHost.WaitForExit(1000) | Out-Null }
            $readonlySocket.Dispose()
            [IO.File]::SetUnixFileMode($data, $originalMode)
        }
    }
    <#
    .SYNOPSIS
    Starts the host as a console over the recording gate.
    .PARAMETER DataDirectory
    The data folder of the host.
    .OUTPUTS
    A table of the process, its API port and the copies of its two streams.
    #>
    function Start-ConsoleFixture([string] $DataDirectory) {
        $device = Get-FreePort
        $api = Get-FreePort
        while ($api -eq $device) { $api = Get-FreePort }
        $consoleInfo = [Diagnostics.ProcessStartInfo]::new($Executable)
        $consoleInfo.UseShellExecute = $false
        $consoleInfo.RedirectStandardOutput = $true
        $consoleInfo.RedirectStandardError = $true
        $consoleInfo.Environment['QVNTUNER_TOKEN'] = $childToken
        foreach ($arg in @('--emulate', $gate, '--data', $DataDirectory, '--port', "$device", '--api-port', "$api", '--guide-seconds', '0')) {
            $consoleInfo.ArgumentList.Add($arg)
        }
        $process = [Diagnostics.Process]::Start($consoleInfo)
        return @{ Process = $process; Api = $api; Out = $process.StandardOutput.ReadToEndAsync(); Err = $process.StandardError.ReadToEndAsync() }
    }

    if ((& id -u) -ne '0') {
        $originalMode = [IO.File]::GetUnixFileMode($data)
        $readonlyMode = [IO.UnixFileMode]::UserRead -bor [IO.UnixFileMode]::UserExecute
        [IO.File]::SetUnixFileMode($data, $readonlyMode)
        $restoredConsole = $null
        try {
            $restoredConsole = Start-ConsoleFixture $data
            $deadline = [DateTime]::UtcNow.AddSeconds(10)
            $health = $null
            do {
                try { $health = Invoke-RestMethod "http://127.0.0.1:$($restoredConsole.Api)/api/v1/health" -TimeoutSec 1 }
                catch { $health = $null }
                if ($health -or $restoredConsole.Process.HasExited) { break }
                Start-Sleep -Milliseconds 50
            } while ([DateTime]::UtcNow -lt $deadline)
            if (-not $health -or $health.lineup -ne 'restored' -or $health.scanRefusal) {
                throw 'Console with restored channels did not serve them without a scan'
            }
            $scan = Invoke-RestMethod "http://127.0.0.1:$($restoredConsole.Api)/api/v1/scan" -TimeoutSec 3
            if ($scan.running -or $scan.generation -ne 2) { throw 'Console scanned a restored line-up unasked' }
            $refused = Invoke-WebRequest "http://127.0.0.1:$($restoredConsole.Api)/api/v1/scan" -Method Post -Headers @{Authorization="Bearer $childToken"} -SkipHttpErrorCheck -TimeoutSec 3
            if ($refused.StatusCode -ne 503 -or ($refused.Content | ConvertFrom-Json).code -ne 'scan.persistence_refused') {
                throw 'Read-only storage did not refuse the scan asked of the console'
            }
            $scan = Invoke-RestMethod "http://127.0.0.1:$($restoredConsole.Api)/api/v1/scan" -TimeoutSec 3
            if ($scan.running -or $scan.generation -ne 2) { throw 'Console changed the refused generation' }
            if ([FixtureFifo]::kill($restoredConsole.Process.Id, 15) -ne 0 -or
                -not $restoredConsole.Process.WaitForExit(5000) -or $restoredConsole.Process.ExitCode -ne 0) {
                throw 'Restored console failed shutdown'
            }
        } finally {
            if ($restoredConsole -and -not $restoredConsole.Process.HasExited) {
                $restoredConsole.Process.Kill(); $restoredConsole.Process.WaitForExit(1000) | Out-Null
            }
            [IO.File]::SetUnixFileMode($data, $originalMode)
        }

        $emptyData = Join-Path $Work 'empty-console'
        New-Item -ItemType Directory -Path $emptyData | Out-Null
        $emptyMode = [IO.File]::GetUnixFileMode($emptyData)
        [IO.File]::SetUnixFileMode($emptyData, $readonlyMode)
        $emptyConsole = $null
        try {
            $emptyConsole = Start-ConsoleFixture $emptyData
            if (-not $emptyConsole.Process.WaitForExit(5000) -or $emptyConsole.Process.ExitCode -ne 1) {
                throw 'Console without a mapping did not fail the refused initial scan'
            }
            if ($emptyConsole.Err.GetAwaiter().GetResult() -notmatch 'scan\.persistence_refused') {
                throw 'Empty console did not name the storage refusal'
            }
        } finally {
            if ($emptyConsole -and -not $emptyConsole.Process.HasExited) {
                $emptyConsole.Process.Kill(); $emptyConsole.Process.WaitForExit(1000) | Out-Null
            }
            [IO.File]::SetUnixFileMode($emptyData, $emptyMode)
        }
        Write-Output 'Read-only console: restored mapping served without a scan, asked scan refused by name; empty mapping exited one.'
    }
} finally {
    foreach ($owned in @($process, $child, $readonlyHost, $restoredConsole.Process, $emptyConsole.Process)) {
        if ($owned) {
            if (-not $owned.HasExited) { $owned.Kill($true); $null = $owned.WaitForExit(2000) }
            $owned.Dispose()
        }
    }
    foreach ($boundSocket in @($socket, $readonlySocket)) { if ($boundSocket) { $boundSocket.Dispose() } }
    foreach ($path in @($socketPath, $readonlySocketPath)) {
        if ($path -and (Split-Path $path -Parent) -ceq '/tmp' -and (Split-Path $path -Leaf) -cmatch '^qvntuner-notify-[0-9a-f]{32}$') {
            Remove-Item -LiteralPath $path -Force -ErrorAction SilentlyContinue
        }
    }
    $resolved = (Resolve-Path -LiteralPath $Work).Path
    if ((Split-Path $resolved -Parent) -cne $workParent -or (Split-Path $resolved -Leaf) -cnotmatch '^[0-9a-f]{32}$' -or
        ((Get-Item -LiteralPath $resolved -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Unsafe systemd fixture cleanup' }
    Remove-Item -LiteralPath $resolved -Recurse -Force
}
