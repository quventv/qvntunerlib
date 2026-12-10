# Reads the findings of clang-tidy into the keys the count is made of; check-clang-tidy.ps1 and its test both read through it.

# The form of a key: the path, the line, the column, a space and the check.
$script:FindingKeyForm = '^\S+:\d+:\d+ [A-Za-z0-9._,-]+$'

<#
.SYNOPSIS
Turns one line of clang-tidy output into the key of its finding.
.PARAMETER Line
A line of the output.
.PARAMETER Root
The root of the repository, with forward slashes and no closing slash.
.OUTPUTS
The key `path:line:column check`, or nothing for a line that is not a finding.
.NOTES
The path is relative to the root, with forward slashes, and `src/<folder>/../` is collapsed to `src/`, so a header reached by two paths
is one file. A key that does not have the form above is an error, so that a count made of malformed keys does not pass.
#>
function Get-FindingKey {
    [CmdletBinding()]
    param([Parameter(Mandatory)] [string] $Line, [Parameter(Mandatory)] [string] $Root)
    $pattern = '^(?<file>(?:[A-Za-z]:)?[^:]+):(?<line>\d+):(?<column>\d+): (warning|error): .* \[(?<check>[^\]]+)\]$'
    if ($Line -notmatch $pattern) { return }
    # Read the fields before anything else matches: a second -match replaces them.
    $file = $Matches['file']
    $row = $Matches['line']
    $column = $Matches['column']
    $check = $Matches['check']
    $path = ($file -replace '\\', '/').Replace("$Root/", '')
    do {
        $before = $path
        $path = $before -replace '^src/[^/]+/\.\./', 'src/'
    } while ($path -ne $before)
    $key = '{0}:{1}:{2} {3}' -f $path, $row, $column, $check
    if ($key -notmatch $script:FindingKeyForm) { throw "A finding has a key of no valid form: '$key' from '$Line'." }
    return $key
}

<#
.SYNOPSIS
Reads the lines of clang-tidy output into the distinct keys of its findings, sorted.
#>
function Get-FindingKeys {
    [CmdletBinding()]
    param([Parameter(Mandatory)] [AllowEmptyCollection()] [string[]] $Lines, [Parameter(Mandatory)] [string] $Root)
    $Lines | ForEach-Object { Get-FindingKey -Line $_ -Root $Root } | Sort-Object -Unique
}
