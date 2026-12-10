<#
.SYNOPSIS
Counts what clang-tidy finds in the project's files and compares the count with the baseline, which only goes down.

.DESCRIPTION
The baseline of cmake/ci/clang-tidy-baseline.txt was measured by this method, which the script repeats to the letter:

1. The files are every `.cpp` of compile_commands.json under the root of the repository and not under `build/`, once each, sorted.
   A header is not a translation unit: it is reached through the header filter below.
2. One clang-tidy runs for each file, six at a time, with a time limit of 120 seconds, as
   `clang-tidy --quiet -p <BuildDir> --header-filter=^<root>/(src|include|tests)/ --extra-arg=--target=<Target>
   --extra-arg=-isystem --extra-arg=<folder> (one pair for each of the system include folders)
   --extra-arg=-Wno-unknown-warning-option --extra-arg=-Wno-unused-command-line-argument <file>`.
   The checks are those of the `.clang-tidy` that sits beside the file.
3. A finding is a line `<file>:<line>:<column>: warning|error: <message> [<check>]`.
4. The path is made relative to the root with forward slashes, and the same header reached by different paths is one file: while
   a path holds `src/<folder>/../` that piece becomes `src/`.
5. A finding is counted once for its file, line, column and check, so the count is the number of distinct four-field keys.

The defaults of the target and of the include folders are those of the machine that measured the baseline: the Visual Studio clang-tidy
22.1.3 with the MSYS2 UCRT64 GCC 16.2.0 headers, over a compilation database made with `cmake --preset gcc -DQVN_SENTRY=OFF`. Another
host measures another number: it declares its own target and folders and measures the baseline again with -Update.
#>
[CmdletBinding()]
param(
    # The build folder that holds compile_commands.json.
    [Parameter(Mandatory)] [string] $BuildDir,
    [string] $ClangTidy = 'clang-tidy',
    # The target the sources are analysed for.
    [string] $Target = 'x86_64-w64-windows-gnu',
    # The system include folders of the build host, each given to clang-tidy as -isystem.
    [string[]] $SystemIncludes = @('C:/msys64/ucrt64/include/c++/16.2.0', 'C:/msys64/ucrt64/include/c++/16.2.0/x86_64-w64-mingw32', 'C:/msys64/ucrt64/include'),
    # The folders of the repository whose headers are counted.
    [string] $HeaderFolders = 'src|include|tests',
    [int] $Parallel = 6,
    [int] $TimeoutSeconds = 120,
    [string] $Baseline = (Join-Path $PSScriptRoot 'clang-tidy-baseline.txt'),
    [string] $Report = (Join-Path $BuildDir 'clang-tidy-report.txt'),
    # Writes the count that was found into the baseline instead of comparing.
    [switch] $Update
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path -replace '\\', '/'
$commands = Join-Path $BuildDir 'compile_commands.json'
if (-not (Test-Path $commands)) { throw "No compile_commands.json in $BuildDir; configure with CMAKE_EXPORT_COMPILE_COMMANDS=ON." }

$files = (Get-Content $commands -Raw | ConvertFrom-Json).file |
    ForEach-Object { $_ -replace '\\', '/' } |
    Where-Object { $_ -like "$root/*" -and $_ -notlike "$root/build/*" -and $_ -like '*.cpp' } |
    Sort-Object -Unique
Write-Host "Checking $($files.Count) files with $ClangTidy for $Target"

$output = Join-Path $BuildDir 'clang-tidy-output'
if (Test-Path $output) { Remove-Item -Recurse -Force $output }
New-Item -ItemType Directory -Force $output | Out-Null
$arguments = @('--quiet', '-p', $BuildDir, "--header-filter=^$([regex]::Escape($root))/($HeaderFolders)/", "--extra-arg=--target=$Target")
foreach ($folder in $SystemIncludes) { $arguments += @('--extra-arg=-isystem', "--extra-arg=$folder") }
$arguments += @('--extra-arg=-Wno-unknown-warning-option', '--extra-arg=-Wno-unused-command-line-argument')
$files | ForEach-Object -ThrottleLimit $Parallel -Parallel {
    $name = ($_.Substring($using:root.Length + 1) -replace '[/\\:]', '_')
    $out = Join-Path $using:output "$name.txt"
    $process = Start-Process -FilePath $using:ClangTidy -ArgumentList (@($using:arguments) + @($_)) -NoNewWindow -PassThru -RedirectStandardOutput $out -RedirectStandardError "$out.err"
    if (-not $process.WaitForExit($using:TimeoutSeconds * 1000)) {
        $process.Kill($true)
        Set-Content "$out.timeout" "timeout $($using:TimeoutSeconds) s"
    }
}
$timeouts = @(Get-ChildItem $output -Filter '*.timeout').Count
if ($timeouts -ne 0) { throw "clang-tidy timed out on $timeouts files; the count would be short." }

$pattern = '^(?<file>(?:[A-Za-z]:)?[^:]+):(?<line>\d+):(?<column>\d+): (warning|error): .* \[(?<check>[^\]]+)\]$'
$found = Get-ChildItem $output -Filter '*.txt' | ForEach-Object { Get-Content $_ } | ForEach-Object {
    if ($_ -match $pattern) {
        $path = ($Matches.file -replace '\\', '/').Replace("$root/", '')
        while ($path -match '^src/[^/]+/\.\./') { $path = $path -replace '^src/[^/]+/\.\./', 'src/' }
        '{0}:{1}:{2} {3}' -f $path, $Matches.line, $Matches.column, $Matches.check
    }
} | Sort-Object -Unique
Set-Content -Path $Report -Value $found
$count = @($found).Count
$areas = $found | ForEach-Object { ($_ -split '/')[0] } | Group-Object | Sort-Object Count -Descending
foreach ($area in $areas) { Write-Host ('{0,5}  {1}' -f $area.Count, $area.Name) }
if ($Update) {
    Set-Content -Path $Baseline -Value @('# Findings of clang-tidy in the project, measured as the header of check-clang-tidy.ps1 says; the count only goes down.', $count)
    Write-Host "Baseline set to $count."
    return
}
$allowed = [int](Get-Content $Baseline | Where-Object { $_ -match '^\d+$' } | Select-Object -First 1)
Write-Host "clang-tidy: $count findings, $allowed allowed. The report is $Report."
if ($count -gt $allowed) { throw "clang-tidy found $($count - $allowed) more findings than the baseline allows." }
if ($count -lt $allowed) { throw "The baseline is stale: lower it from $allowed to $count with -Update." }