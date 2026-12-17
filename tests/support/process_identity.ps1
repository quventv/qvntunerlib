<#
.SYNOPSIS
Gets a value that tells a process from another that took its identifier.
.PARAMETER Process
The process.
.OUTPUTS
The start of the process, or null when it ended and nobody has its status.
#>
function Get-FixtureStartIdentity([Diagnostics.Process] $Process) {
    if ($IsLinux) {
        $stat = [IO.File]::ReadAllText("/proc/$($Process.Id)/stat")
        $fields = $stat.Substring($stat.LastIndexOf(')') + 2).Split(' ', [StringSplitOptions]::RemoveEmptyEntries)
        return [long]$fields[19]
    }
    # An ended process awaiting its parent has no start time and is nobody's.
    $started = $Process.StartTime
    if ($null -eq $started) { return $null }
    return $started.ToUniversalTime().Ticks
}
