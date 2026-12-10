[CmdletBinding()]
param(
    # The build folder that holds compile_commands.json.
    [Parameter(Mandatory)] [string] $BuildDir,
    [string] $ClangTidy = 'clang-tidy',
    [string] $Baseline = (Join-Path $PSScriptRoot 'clang-tidy-baseline.txt'),
    [string] $Report = (Join-Path $BuildDir 'clang-tidy-report.txt'),
    # Writes the count that was found into the baseline instead of comparing.
    [switch] $Update
)
# Counts what clang-tidy finds in the project's files; the count may only go down.
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$commands = Join-Path $BuildDir 'compile_commands.json'
if (-not (Test-Path $commands)) { throw "No compile_commands.json in $BuildDir; configure with CMAKE_EXPORT_COMPILE_COMMANDS=ON." }
$ours = [regex]::Escape(($root -replace '\\', '/')) + '/(src|tests|examples)/'
$files = (Get-Content $commands -Raw | ConvertFrom-Json).file |
    ForEach-Object { $_ -replace '\\', '/' } |
    Where-Object { $_ -match "^$ours" -and $_ -notmatch '/(third_party|_deps)/' } |
    Sort-Object -Unique
Write-Host "Checking $($files.Count) files with $ClangTidy"
$pattern = '^(?<file>.+?):(?<line>\d+):\d+: (warning|error): .*\[(?<check>[^\]]+)\]$'
$found = $files | ForEach-Object -ThrottleLimit ([Environment]::ProcessorCount) -Parallel {
    & $using:ClangTidy -p $using:BuildDir --quiet $_ 2>$null
} | ForEach-Object {
    if ($_ -match $pattern) {
        $path = $Matches.file -replace '\\', '/'
        if ($path -match "^$ours") { '{0}:{1} {2}' -f ($path.Substring($root.Length + 1)), $Matches.line, $Matches.check }
    }
} | Sort-Object -Unique
Set-Content -Path $Report -Value $found
$count = @($found).Count
$areas = $found | ForEach-Object { ($_ -split '/')[0..1] -join '/' } | Group-Object | Sort-Object Count -Descending
foreach ($area in $areas) { Write-Host ('{0,5}  {1}' -f $area.Count, $area.Name) }
if ($Update) {
    Set-Content -Path $Baseline -Value @('# Findings of clang-tidy in the project; the count only goes down.', $count)
    Write-Host "Baseline set to $count."
    return
}
$allowed = [int](Get-Content $Baseline | Where-Object { $_ -match '^\d+$' } | Select-Object -First 1)
Write-Host "clang-tidy: $count findings, $allowed allowed. The report is $Report."
if ($count -gt $allowed) { throw "clang-tidy found $($count - $allowed) more findings than the baseline allows." }
if ($count -lt $allowed) { throw "The baseline is stale: lower it from $allowed to $count with -Update." }