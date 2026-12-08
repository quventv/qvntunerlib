[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $ForkRoot,
    [Parameter(Mandatory)] [string] $Output
)
$ErrorActionPreference = 'Stop'
$ForkRoot = (Resolve-Path -LiteralPath $ForkRoot).Path
if (Test-Path -LiteralPath $Output) { throw 'TSDuck SDK destination already exists' }
$release = Join-Path $ForkRoot 'bin/Release-x64'
foreach ($component in @('tscore','tsduck')) {
    $include = New-Item -ItemType Directory -Path (Join-Path $Output "include/$component")
    $headers = @(Get-ChildItem (Join-Path $ForkRoot "src/lib$component") -Recurse -File -Filter '*.h' | Group-Object Name)
    foreach ($group in $headers) {
        $source = if ($group.Count -eq 1) { $group.Group[0] } else {
            $windows = @($group.Group | Where-Object FullName -match '[\\/]windows[\\/]')
            if ($windows.Count -ne 1) { throw "Ambiguous TSDuck header: $($group.Name)" }
            $windows[0]
        }
        Copy-Item -LiteralPath $source.FullName -Destination $include.FullName
    }
    Copy-Item -LiteralPath (Join-Path $ForkRoot "bin/include/$component.h") -Destination $include.FullName
}
$bin = New-Item -ItemType Directory -Path (Join-Path $Output 'bin')
$lib = New-Item -ItemType Directory -Path (Join-Path $Output 'lib/Release-Win64')
foreach ($component in @('tscore','tsduck')) {
    Copy-Item -LiteralPath (Join-Path $release "$component.dll") -Destination $bin.FullName
    Copy-Item -LiteralPath (Join-Path $release "$component.dll") -Destination $lib.FullName
    Copy-Item -LiteralPath (Join-Path $release "$component.lib") -Destination $lib.FullName
}
Get-ChildItem -LiteralPath $release -File | Where-Object Name -match '^ts(?:core|duck)\..+\.(xml|names)$' | Copy-Item -Destination $bin.FullName
foreach ($name in @('LICENSE.txt','OTHERS.txt')) {
    Copy-Item -LiteralPath (Join-Path $ForkRoot $name) -Destination $Output
}
