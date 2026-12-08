function Get-FixtureStartIdentity([Diagnostics.Process] $Process) {
    if ($IsLinux) {
        $stat = [IO.File]::ReadAllText("/proc/$($Process.Id)/stat")
        $fields = $stat.Substring($stat.LastIndexOf(')') + 2).Split(' ', [StringSplitOptions]::RemoveEmptyEntries)
        return [long]$fields[19]
    }
    return $Process.StartTime.ToUniversalTime().Ticks
}
