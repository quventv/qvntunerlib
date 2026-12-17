# Proves that the keys of the clang-tidy count are read as they should be, over a sample of its output and without clang-tidy.
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../cmake/ci/clang-tidy-findings.ps1')

$failures = [System.Collections.Generic.List[string]]::new()
<#
.SYNOPSIS
Records a failure when a condition does not hold.
.PARAMETER condition
The condition that must hold.
.PARAMETER what
The sentence recorded when it does not.
#>
function Expect([bool] $condition, [string] $what) { if (-not $condition) { $failures.Add($what) } }

$sample = Get-Content (Join-Path $PSScriptRoot 'fixtures/clang-tidy/sample-output.txt')
$keys = @(Get-FindingKeys -Lines $sample -Root 'C:/r')
$expected = @(
    'src/adapters/z.hpp:9:1 cert-baz',
    'src/application/x.hpp:12:5 bugprone-foo',
    'src/application/y.hpp:7:3 misc-bar',
    'src/delivery/w.hpp:2:8 readability-qux',
    'tests/t.cpp:3:2 performance-quux') | Sort-Object

Expect ($keys.Count -eq $expected.Count) "expected $($expected.Count) keys, read $($keys.Count): $($keys -join '; ')"
Expect (($keys -join "`n") -ceq ($expected -join "`n")) "the keys read are not the keys expected: $($keys -join '; ')"
Expect (-not ($keys | Where-Object { $_ -match '::|: $' })) 'a key is malformed'

# The two paths of one header are one finding, and a line that is no finding gives no key.
Expect ($null -eq (Get-FindingKey -Line 'C:/r/src/x.cpp:1:1: note: a note is no finding' -Root 'C:/r')) 'a note gave a key'
Expect ($null -eq (Get-FindingKey -Line '1 warning generated.' -Root 'C:/r')) 'a summary line gave a key'

# A key that has not the form is refused, so that a false count cannot pass.
$refused = $false
try { Get-FindingKey -Line 'C:/r/src/x.hpp:4:2: warning: m [a check with spaces]' -Root 'C:/r' | Out-Null } catch { $refused = $true }
Expect $refused 'a key of no valid form was accepted'

# A path outside the root keeps its place and its drive.
Expect ((Get-FindingKey -Line 'C:/elsewhere/h.hpp:5:6: warning: m [bugprone-x]' -Root 'C:/r') -ceq 'C:/elsewhere/h.hpp:5:6 bugprone-x') 'a path outside the root was changed'

if ($failures.Count -ne 0) {
    $failures | ForEach-Object { Write-Error $_ -ErrorAction Continue }
    exit 1
}
Write-Host 'The findings of clang-tidy are read into their keys.'
