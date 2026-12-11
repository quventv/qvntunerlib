Set-StrictMode -Version Latest

function Read-NativeMachine([string] $Path) {
    $stream = [IO.File]::OpenRead($Path)
    $reader = [IO.BinaryReader]::new($stream)
    try {
        if ($stream.Length -lt 20) { throw 'Truncated binary header' }
        $magic = $reader.ReadUInt32()
        if (($magic -band 0xffff) -eq 0x5a4d) {
            if ($stream.Length -lt 64) { throw 'Truncated PE header' }
            $stream.Position = 0x3c
            $offset = $reader.ReadUInt32()
            if ($offset -lt 64 -or [uint64]$offset + 26 -gt [uint64]$stream.Length) { throw 'Invalid PE offset' }
            $stream.Position = $offset
            if ($reader.ReadUInt32() -ne 0x4550) { throw 'Invalid PE signature' }
            $machine = $reader.ReadUInt16()
            $stream.Position = [uint64]$offset + 20
            $optionalSize = $reader.ReadUInt16()
            if ($optionalSize -lt 2 -or [uint64]$offset + 24 + $optionalSize -gt [uint64]$stream.Length) { throw 'Truncated PE optional header' }
            $stream.Position = [uint64]$offset + 24
            if ($reader.ReadUInt16() -ne 0x20b) { throw 'Unsupported PE optional header' }
            $architecture = switch ($machine) { 0x8664 {'x64'} 0xaa64 {'arm64'} default {throw 'Unsupported PE machine'} }
            return @{ Format='PE'; Architecture=$architecture }
        }
        if ($magic -eq 0x464c457f) {
            if ($stream.Length -lt 64) { throw 'Truncated ELF64 header' }
            $class = $reader.ReadByte()
            $encoding = $reader.ReadByte()
            $version = $reader.ReadByte()
            if ($class -ne 2 -or $encoding -ne 1 -or $version -ne 1) { throw 'Unsupported ELF class, encoding or version' }
            $stream.Position = 18
            $machine = $reader.ReadUInt16()
            $architecture = switch ($machine) { 62 {'x64'} 183 {'arm64'} default {throw 'Unsupported ELF machine'} }
            return @{ Format='ELF'; Architecture=$architecture }
        }
        if ($magic -eq [uint32]0xfeedfacfL) {
            if ($stream.Length -lt 32) { throw 'Truncated Mach-O header' }
            $machine = $reader.ReadUInt32()
            $architecture = switch ($machine) { 0x01000007 {'x64'} 0x0100000c {'arm64'} default {throw 'Unsupported Mach-O machine'} }
            return @{ Format='Mach-O'; Architecture=$architecture }
        }
        if ($magic -eq [uint32]0xbebafecaL) {
            # A universal container, its header big-endian. Some libraries ship one holding a single
            # machine; the payload of one RID takes no other kind.
            if ($stream.Length -lt 28) { throw 'Truncated universal Mach-O header' }
            $header = $reader.ReadBytes(8)
            [Array]::Reverse($header)
            if ([BitConverter]::ToUInt32($header, 4) -ne 1) { throw 'Unsupported universal Mach-O' }
            $architecture = switch ([BitConverter]::ToUInt32($header, 0)) { 0x01000007 {'x64'} 0x0100000c {'arm64'} default {throw 'Unsupported Mach-O machine'} }
            return @{ Format='Mach-O'; Architecture=$architecture }
        }
        throw 'Unrecognized native binary'
    } finally { $reader.Dispose(); $stream.Dispose() }
}

function Assert-NativeMachine([string] $Path, [string] $Rid) {
    $parts = $Rid.Split('-')
    if ($parts.Length -ne 2) { throw 'Invalid RID' }
    $format = switch ($parts[0]) { 'win' {'PE'} 'linux' {'ELF'} 'osx' {'Mach-O'} default {throw 'Unsupported RID'} }
    $machine = Read-NativeMachine $Path
    if ($machine.Format -cne $format -or $machine.Architecture -cne $parts[1]) { throw "Binary machine does not match RID: $Rid" }
}

# One row per MSYS2 environment that builds the Windows host; MSVC builds the bridges for the same machine.
$script:WindowsEnvironments = [Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
$script:WindowsEnvironments['UCRT64'] = [pscustomobject]@{
    Name = 'UCRT64'; Rid = 'win-x64'; Preset = 'gcc'; Compiler = 'g++'; HostTree = 'gcc'; LicencePrefix = 'ucrt'
    MsvcPlatform = 'x64'; RedistFolder = 'x64'; VcpkgTriplet = 'x64-windows'; TsduckLibrary = 'Release-Win64'
    RuntimeLicences = [ordered]@{ libgcc = 'libgcc'; libwinpthread = 'libwinpthread' }
}
$script:WindowsEnvironments['CLANG64'] = [pscustomobject]@{
    Name = 'CLANG64'; Rid = 'win-x64'; Preset = 'mingw-clang'; Compiler = 'clang++'; HostTree = 'clang64'; LicencePrefix = 'clang64'
    MsvcPlatform = 'x64'; RedistFolder = 'x64'; VcpkgTriplet = 'x64-windows'; TsduckLibrary = 'Release-Win64'
    RuntimeLicences = [ordered]@{ libcxx = 'libc++'; libunwind = 'libunwind'; libwinpthread = 'libwinpthread' }
}
$script:WindowsEnvironments['CLANGARM64'] = [pscustomobject]@{
    Name = 'CLANGARM64'; Rid = 'win-arm64'; Preset = 'mingw-clang'; Compiler = 'clang++'; HostTree = 'clangarm64'; LicencePrefix = 'clangarm64'
    MsvcPlatform = 'ARM64'; RedistFolder = 'arm64'; VcpkgTriplet = 'arm64-windows'; TsduckLibrary = 'Release-Arm64'
    RuntimeLicences = [ordered]@{ libcxx = 'libc++'; libunwind = 'libunwind'; libwinpthread = 'libwinpthread' }
}

# Answers the build facts of one MSYS2 environment, and refuses an environment no row describes.
function Get-WindowsEnvironment([string] $Name) {
    $environment = $null
    if (-not $script:WindowsEnvironments.TryGetValue($Name, [ref]$environment)) { throw "Unsupported MSYS2 environment: $Name" }
    return $environment
}

function Invoke-NativeProbe([string] $Executable, [string[]] $Arguments, [int] $TimeoutMilliseconds = 10000) {
    if (-not ('QvnNativeProbe' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'NativeProbe.cs') }
    if ($IsWindows) { . (Join-Path $PSScriptRoot 'NoNativeDialogs.ps1') }
    $info = [Diagnostics.ProcessStartInfo]::new($Executable)
    $info.WorkingDirectory = Split-Path $Executable -Parent
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.Environment.Clear()
    if ($IsWindows) {
        $info.Environment['SystemRoot'] = $env:SystemRoot
        $info.Environment['WINDIR'] = $env:SystemRoot
        $info.Environment['PATH'] = "$env:SystemRoot\System32;$env:SystemRoot"
        $info.Environment['TEMP'] = [IO.Path]::GetTempPath()
        $info.Environment['TMP'] = [IO.Path]::GetTempPath()
    } else {
        # The probe leads its own session, so that one signal reaches whatever it leaves behind.
        if ($IsMacOS) {
            $info.FileName = '/usr/bin/perl'
            $info.ArgumentList.Add('-e')
            $info.ArgumentList.Add('use POSIX (); POSIX::setsid() != -1 or die; exec { $ARGV[0] } @ARGV; die')
        } else {
            $info.FileName = '/usr/bin/setsid'
        }
        $info.ArgumentList.Add($Executable)
        $info.Environment['PATH'] = '/usr/bin:/bin'
        $info.Environment['LC_ALL'] = 'C'
        $info.Environment['HOME'] = $info.WorkingDirectory
    }
    foreach ($argument in $Arguments) { $info.ArgumentList.Add($argument) }
    $output = [QvnNativeProbe]::Run($info, $TimeoutMilliseconds, 4096)
    $line = $output.TrimEnd("`r", "`n")
    if ($line.Contains("`n") -or $line.Contains("`r") -or $line.Length -eq 0) { throw 'Invalid native probe output' }
    return $line
}

function Assert-NativeBuildInfo([string] $Output, [string] $Version, [string] $SourceCommit) {
    $reported = $Output | ConvertFrom-Json -AsHashtable -ErrorAction Stop
    if ($reported -isnot [System.Collections.IDictionary] -or $reported.sourceCommit -isnot [string] -or
        $reported.version -isnot [string] -or $reported.sourceCommit -cnotmatch '^[0-9a-f]{40}$' -or
        $reported.sourceCommit -cne $SourceCommit -or $reported.version -cne $Version) {
        throw 'Embedded build provenance does not match the package'
    }
}

function Test-WindowsOsLibrary([string] $Name) {
    $lower = $Name.ToLowerInvariant()
    # Every API set of the Universal CRT forwards to ucrtbase.dll, which Windows 10 and later carry.
    $ucrt = @('conio','convert','environment','filesystem','heap','locale','math','multibyte','private','process','runtime','stdio','string','time','utility')
    if ($lower -match '^api-ms-win-crt-([a-z]+)-l1-1-0\.dll$' -and $Matches[1] -cin $ucrt) { return $true }
    return $lower -in @(
        'api-ms-win-core-synch-l1-2-0.dll',
        'advapi32.dll','bcrypt.dll','bcryptprimitives.dll','cfgmgr32.dll','combase.dll','comdlg32.dll',
        'crypt32.dll','cryptbase.dll','dbghelp.dll','dnsapi.dll','gdi32.dll','hid.dll','iphlpapi.dll',
        'kernel32.dll','kernelbase.dll','msvcrt.dll','ncrypt.dll','normaliz.dll','ntdll.dll','ole32.dll',
        'oleaut32.dll','powrprof.dll','psapi.dll','quartz.dll','rpcrt4.dll','secur32.dll','setupapi.dll',
        'shell32.dll','shlwapi.dll','ucrtbase.dll','user32.dll','userenv.dll','version.dll','winhttp.dll',
        'wininet.dll','winmm.dll','winscard.dll','wintrust.dll','winusb.dll','ws2_32.dll','wsock32.dll')
}

function Test-DebugRuntimeName([string] $Name) {
    return $Name -match '^(ucrtbased|vcruntime\d+(?:_\d+)?d(?:_.*)?|msvcp\d+d(?:_.*)?|concrt\d+d(?:_.*)?)\.dll$'
}

function Assert-SameNativeFile([string] $First, [string] $Second, [string] $Name) {
    if ((Get-FileHash -LiteralPath $First -Algorithm SHA256).Hash -cne (Get-FileHash -LiteralPath $Second -Algorithm SHA256).Hash) {
        throw "Conflicting dependency: $Name"
    }
}

function Resolve-NativeRuntime([string] $Name, [string[]] $Directories) {
    if ([IO.Path]::GetFileName($Name) -cne $Name -or $Name -match '[/\\]' -or [string]::IsNullOrWhiteSpace($Name)) { throw 'Invalid runtime basename' }
    $selected = $null
    foreach ($directory in $Directories) {
        $candidate = Join-Path $directory $Name
        if (Test-Path -LiteralPath $candidate -PathType Leaf) {
            $candidate = (Resolve-Path -LiteralPath $candidate).Path
            if ($selected) { Assert-SameNativeFile $selected $candidate $Name }
            else { $selected = $candidate }
        }
    }
    return $selected
}

function New-NativePackageStage([string] $Destination) {
    $Destination = [IO.Path]::GetFullPath($Destination)
    if (Test-Path -LiteralPath $Destination) { throw 'Package destination already exists' }
    $parent = Split-Path $Destination -Parent
    New-Item -ItemType Directory -Path $parent -Force | Out-Null
    $stage = Join-Path $parent ('.' + (Split-Path $Destination -Leaf) + '.' + [Guid]::NewGuid().ToString('N') + '.tmp')
    New-Item -ItemType Directory -Path $stage | Out-Null
    return $stage
}

function Remove-NativePackageStage([string] $Stage, [string] $Destination) {
    if (-not (Test-Path -LiteralPath $Stage -PathType Container)) { return }
    $parent = (Resolve-Path -LiteralPath (Split-Path ([IO.Path]::GetFullPath($Destination)) -Parent)).Path
    if ((Get-Item -LiteralPath $Stage -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Linked package stage' }
    $resolved = (Resolve-Path -LiteralPath $Stage).Path
    $leaf = Split-Path $resolved -Leaf
    $expected = '.' + (Split-Path $Destination -Leaf) + '.'
    $comparison = if ($IsWindows) {[StringComparison]::OrdinalIgnoreCase} else {[StringComparison]::Ordinal}
    if (-not $resolved.StartsWith($parent + [IO.Path]::DirectorySeparatorChar, $comparison) -or
        -not $leaf.StartsWith($expected, [StringComparison]::Ordinal) -or $leaf -notmatch '\.[0-9a-f]{32}\.tmp$' -or
        (Split-Path $resolved -Parent) -ne $parent) { throw 'Refusing to remove a path outside the package stage' }
    Remove-Item -LiteralPath $resolved -Recurse -Force
}

function Complete-NativePackageStage([string] $Stage, [string] $Destination) {
    if (Test-Path -LiteralPath $Destination) { throw 'Package destination already exists' }
    [IO.Directory]::Move($Stage, $Destination)
}

function Get-GlibcRequirement([string[]] $Lines) {
    $required = [version]'0.0'
    $needs = $false
    foreach ($line in $Lines) {
        if ($line -match '^Version needs section') { $needs = $true; continue }
        if ($line -match '^Version .* section') { $needs = $false; continue }
        if (-not $needs) { continue }
        if ($line -match 'Name:\s+GLIBC_PRIVATE\b') { throw 'Private glibc symbol dependency' }
        if ($line -match 'Name:\s+GLIBC_(\d+\.\d+(?:\.\d+)?)\b') {
            $candidate = [version]$Matches[1]
            if ($candidate -gt $required) { $required = $candidate }
        }
    }
    return $required
}

function Assert-SystemFloor([string] $System, [version] $Required, [version] $Declared) {
    if ($Required -gt $Declared) { throw "Required $System $Required exceeds declared floor $Declared" }
}

function Read-MachOLoadCommands([string[]] $Lines) {
    $command = $null
    $id = $null
    $platforms = [Collections.Generic.List[int]]::new()
    $floors = [Collections.Generic.List[version]]::new()
    $dependencies = [Collections.Generic.List[string]]::new()
    $runPaths = [Collections.Generic.List[string]]::new()
    $loads = 'LC_LOAD_DYLIB','LC_LOAD_WEAK_DYLIB','LC_REEXPORT_DYLIB','LC_LOAD_UPWARD_DYLIB','LC_LAZY_LOAD_DYLIB'
    foreach ($line in $Lines) {
        if ($line -match '^\s*cmd\s+(\S+)\s*$') { $command = $Matches[1]; continue }
        if ($line -match '^\s*name\s+(.+?)\s+\(offset \d+\)\s*$') {
            if ($command -ceq 'LC_ID_DYLIB') { $id = $Matches[1] }
            elseif ($command -cin $loads) { $dependencies.Add($Matches[1]) }
            continue
        }
        if ($command -ceq 'LC_RPATH' -and $line -match '^\s*path\s+(.+?)\s+\(offset \d+\)\s*$') { $runPaths.Add($Matches[1]); continue }
        if ($command -ceq 'LC_BUILD_VERSION' -and $line -match '^\s*platform\s+(\d+)\s*$') { $platforms.Add([int]$Matches[1]); continue }
        if ($command -ceq 'LC_BUILD_VERSION' -and $line -match '^\s*minos\s+(\d+\.\d+(?:\.\d+)?)\s*$') { $floors.Add([version]$Matches[1]) }
    }
    if ($platforms.Count -ne 1 -or $platforms[0] -ne 1 -or $floors.Count -ne 1) { throw 'Mach-O file does not state one macOS deployment target' }
    return @{ Id=$id; Dependencies=[string[]]$dependencies; RunPaths=[string[]]$runPaths; MinimumSystem=$floors[0] }
}

function Test-MacSystemLibrary([string] $Reference) {
    return $Reference -cmatch '^(/usr/lib/|/System/Library/)' -and $Reference -notmatch '/\.\.?(/|$)'
}

function Resolve-MachODependencies($Commands, [string] $Source, [string[]] $Directories) {
    $loader = Split-Path $Source -Parent
    foreach ($reference in $Commands.Dependencies) {
        if (Test-MacSystemLibrary $reference) { continue }
        if ($reference -match '\.framework/') { throw "Framework outside the system: $reference" }
        $name = Split-Path $reference -Leaf
        $path = $null
        if ($reference.StartsWith('/')) {
            $path = $reference
        } elseif ($reference -cmatch '^@loader_path/') {
            $path = Join-Path $loader $reference.Substring('@loader_path/'.Length)
        } elseif ($reference -cmatch '^@rpath/') {
            # The first run path that holds the file, as dyld takes it, then the directories the producer names.
            foreach ($runPath in $Commands.RunPaths) {
                $candidate = Join-Path ($runPath -creplace '^@loader_path', $loader) $reference.Substring('@rpath/'.Length)
                if (Test-Path -LiteralPath $candidate -PathType Leaf) { $path = $candidate; break }
            }
            if (-not $path) { $path = Resolve-NativeRuntime $name (@($loader) + $Directories) }
        } else {
            throw "Unsupported Mach-O reference: $reference"
        }
        if (-not $path -or -not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Unresolved Mach-O dependency: $reference" }
        [ordered]@{reference=$reference; name=$name; path=$path}
    }
}

function Assert-RelocatedMachO($Commands, [string] $Name, [string] $Stage) {
    if ($Commands.RunPaths.Count -ne 0) { throw "Run path left in the package: $Name" }
    if ($Commands.Id -and $Commands.Id -cne "@loader_path/$Name") { throw "Install name outside the package: $Name" }
    foreach ($reference in $Commands.Dependencies) {
        if (Test-MacSystemLibrary $reference) { continue }
        if ($reference -cnotmatch '^@loader_path/([^/]+)$' -or -not (Test-Path -LiteralPath (Join-Path $Stage $Matches[1]) -PathType Leaf)) {
            throw "Relocated Mach-O dependency escapes the package: $Name -> $reference"
        }
    }
}

# A rewritten binary does not load unsigned; without an identity the signature is local and claims nothing.
function Get-MacSigningArguments([string] $Identity) {
    if (-not $Identity) { return @('--force', '--sign', '-') }
    return @('--force', '--sign', $Identity, '--timestamp', '--options', 'runtime')
}

function Invoke-MacSigning([string] $Binary, [string] $Identity, [scriptblock] $Codesign) {
    if (-not $Codesign) {
        $Codesign = { param([string[]] $Arguments) $said = & codesign @Arguments 2>&1; @{Code=$LASTEXITCODE; Said="$said"} }
    }
    $arguments = @(Get-MacSigningArguments $Identity) + $Binary
    # The timestamp service refuses a request now and then; every other failure is the build's own.
    foreach ($attempt in 1..3) {
        $result = & $Codesign $arguments
        if ($result.Code -eq 0) { return }
        if ($result.Said -notmatch 'timestamp') { break }
    }
    throw "Cannot sign $(Split-Path $Binary -Leaf): $($result.Said)"
}

function Read-NotarySubmission([string] $Answer) {
    try { $submission = $Answer | ConvertFrom-Json -AsHashtable } catch { throw "Unreadable notary answer: $Answer" }
    if ($submission['status'] -cne 'Accepted' -or $submission['id'] -notmatch '^[0-9a-f-]{36}$') {
        throw "Notarization was not accepted: status '$($submission['status'])', submission '$($submission['id'])'"
    }
    return $submission['id']
}

# A loose executable carries no stapled ticket: the system asks Apple for it when it first runs.
function Invoke-MacNotarization([string] $Folder, [string] $KeychainProfile) {
    $archive = "$Folder.notary.zip"
    try {
        $said = & ditto -c -k --keepParent $Folder $archive 2>&1
        if ($LASTEXITCODE -ne 0) { throw "Cannot archive the payload for notarization: $said" }
        $answer = & xcrun notarytool submit $archive --keychain-profile $KeychainProfile --wait --output-format json
        if ($LASTEXITCODE -ne 0) { throw "Cannot submit the payload for notarization: $answer" }
        return Read-NotarySubmission ($answer -join "`n")
    } finally { Remove-Item -LiteralPath $archive -Force -ErrorAction SilentlyContinue }
}

function Resolve-WindowsRuntimeNotice([string] $Name, [string] $LicencePrefix = 'ucrt') {
    if ($LicencePrefix -cnotmatch '^[a-z0-9]+$') { throw "Invalid licence prefix: $LicencePrefix" }
    # {0} is the MSYS2 environment whose package carried the runtime.
    $rules = [ordered]@{
        '^qvntuner\.exe$|^qvn_(tsduck|satip)_bridge\.dll$' = 'LICENSE'
        '^ts(core|duck)\.dll$|^ts(core|duck)\..+\.(xml|names)$' = 'licenses/tsduck/LICENSE.txt'
        '^(lib)?hdhomerun\.dll$' = 'licenses/libhdhomerun/LICENSE'
        '^sentry\.dll$' = 'licenses/msvc-sentry-native/copyright'
        '^(msvcp|vcruntime|concrt|vcomp)\d+.*\.dll$' = 'licenses/msvc-redist/NOTICE.txt'
        '^lib(gcc_s|stdc\+\+).+\.dll$' = 'licenses/{0}-libgcc/COPYING.RUNTIME'
        '^libc\+\+\.dll$' = 'licenses/{0}-libcxx/LICENSE'
        '^libunwind\.dll$' = 'licenses/{0}-libunwind/LICENSE'
        '^libwinpthread.+\.dll$' = 'licenses/{0}-libwinpthread/COPYING'
        '^libbrotli.+\.dll$' = 'licenses/{0}-brotli/LICENSE'
        '^lib(crypto|ssl)-4-.+\.dll$' = 'licenses/{0}-openssl/LICENSE'
        '^lib(crypto|ssl)-3-.+\.dll$' = 'licenses/msvc-openssl/copyright'
        '^libspdlog.*\.dll$' = 'licenses/{0}-spdlog/LICENSE'
        '^spdlog\.dll$' = 'licenses/msvc-spdlog/copyright'
        '^libfmt.*\.dll$' = 'licenses/{0}-fmt/LICENSE'
        '^fmt\.dll$' = 'licenses/msvc-fmt/copyright'
        '^libz-.+\.dll$' = 'licenses/{0}-zlib/LICENSE'
        '^zlib1\.dll$' = 'licenses/msvc-zlib/copyright'
        '^libzstd.*\.dll$' = 'licenses/{0}-zstd/LICENSE'
    }
    foreach ($pattern in $rules.Keys) { if ($Name -match $pattern) { return $rules[$pattern].Replace('{0}', $LicencePrefix) } }
    throw "No licence mapping for runtime: $Name"
}

function Assert-NativeManifest([string] $Stage, [string[]] $RuntimePaths) {
    $manifestPath = Join-Path $Stage 'manifest.json'
    if (-not (Test-Path -LiteralPath $manifestPath -PathType Leaf)) { throw 'Missing payload manifest' }
    $Manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json -AsHashtable
    if ($Manifest.repository -cne 'https://github.com/quventv/qvntunerlib') { throw 'Invalid package repository' }
    $expected = [Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    foreach ($entry in $Manifest.files) {
        $name = [string]$entry.path
        if ([IO.Path]::IsPathRooted($name) -or $name -match '(^|/)\.\.?(/|$)|\\' -or -not $expected.TryAdd($name, $entry)) { throw "Invalid manifest path: $name" }
    }
    $tree = @(Get-ChildItem -LiteralPath $Stage -Recurse -Force)
    if ($tree | Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint }) { throw 'Linked payload entry' }
    $actual = @($tree | Where-Object { -not $_.PSIsContainer })
    $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($file in $actual) {
        $name = [IO.Path]::GetRelativePath($Stage, $file.FullName).Replace('\','/')
        if ($file.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Linked payload file: $name" }
        if ($name -ceq 'manifest.json') { continue }
        if (-not $expected.ContainsKey($name) -or -not $seen.Add($name)) { throw "Unexpected payload file: $name" }
        $entry = $expected[$name]
        if ($file.Length -ne $entry.size -or (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant() -cne $entry.sha256) {
            throw "Payload digest mismatch: $name"
        }
    }
    if ($seen.Count -ne $expected.Count) { throw 'Manifest files do not match the payload tree' }
    $runtime = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($name in $RuntimePaths) { $null = $runtime.Add($name) }
    $covered = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($entry in $Manifest.closure) {
        if (-not $runtime.Contains($entry.path) -or -not $covered.Add($entry.path) -or -not $expected.ContainsKey($entry.licence) -or
            $runtime.Contains($entry.licence) -or -not $expected.ContainsKey($entry.path) -or $expected[$entry.path].sha256 -cne $entry.sha256) {
            throw "Invalid runtime licence closure: $($entry.path)"
        }
    }
    if ($covered.Count -ne $runtime.Count) { throw 'Runtime licence closure is incomplete' }
}

function Get-VersionSuffix([string] $Suffix = $env:QVN_VERSION_SUFFIX) {
    if ($Suffix -cnotmatch '^(-rc[0-9]{2})?$') { throw 'QVN_VERSION_SUFFIX must be empty or -rcNN' }
    return $Suffix
}

function Read-NativeBuildMetadata([string] $Build) {
    $cache = Join-Path $Build 'CMakeCache.txt'
    function CacheValue([string] $Key) {
        $found = @(Select-String -LiteralPath $cache -Pattern ('^' + [regex]::Escape($Key) + ':[^=]+=(.*)$'))
        if ($found.Count -ne 1) { throw "Missing or duplicate cache metadata: $Key" }
        return $found[0].Matches[0].Groups[1].Value
    }
    $version = CacheValue 'QVN_VERSION'
    $revision = CacheValue 'QVN_SOURCE_COMMIT'
    $type = CacheValue 'CMAKE_BUILD_TYPE'
    $cmakeVersion = '{0}.{1}.{2}' -f (CacheValue 'CMAKE_CACHE_MAJOR_VERSION'), (CacheValue 'CMAKE_CACHE_MINOR_VERSION'), (CacheValue 'CMAKE_CACHE_PATCH_VERSION')
    if ($version -cnotmatch '^[0-9]+\.[0-9]+\.[0-9]+(-rc[0-9]{2})?$' -or $revision -cnotmatch '^[0-9a-f]{40}$' -or $type -cne 'Release') {
        throw 'Invalid Release build metadata'
    }
    $compiler = Join-Path $Build "CMakeFiles/$cmakeVersion/CMakeCXXCompiler.cmake"
    $id = @(Select-String -LiteralPath $compiler -Pattern '^set\(CMAKE_CXX_COMPILER_ID "([^"]+)"\)$')
    $compilerVersion = @(Select-String -LiteralPath $compiler -Pattern '^set\(CMAKE_CXX_COMPILER_VERSION "([^"]+)"\)$')
    if ($id.Count -ne 1 -or $compilerVersion.Count -ne 1) { throw 'Compiler metadata unavailable' }
    return @{ Version=$version; SourceCommit=$revision; CMake=$cmakeVersion;
        Compiler=@{ id=$id[0].Matches[0].Groups[1].Value; version=$compilerVersion[0].Matches[0].Groups[1].Value } }
}

function Assert-NativeCheckout([string] $Root, [string] $SourceCommit) {
    $actual = @(& git -C $Root rev-parse HEAD)
    if ($LASTEXITCODE -ne 0 -or $actual.Count -ne 1 -or $actual[0].Trim() -cne $SourceCommit) {
        throw 'SourceCommit does not match the checkout'
    }
    $status = @(& git -C $Root status --porcelain)
    if ($LASTEXITCODE -ne 0) { throw 'Cannot establish a clean source checkout' }
    if ($status.Count -ne 0) {
        $shown = ($status | Select-Object -First 5) -join '; '
        throw "Source changes or untracked inputs prevent a provenance claim: $shown$($status.Count -gt 5 ? " and $($status.Count - 5) more" : '')"
    }
}

function Get-PinnedTsduckRevision([string] $PinFile = (Join-Path $PSScriptRoot 'ci/tsduck-revision')) {
    $revision = ([string](Get-Content -LiteralPath $PinFile -Raw)).Trim()
    if ($revision -cnotmatch '^[0-9a-f]{40}$') { throw 'The pinned TSDuck revision is not a full revision' }
    return $revision
}

# The version the packaged driver says must be the one the builder expects of the revision it pinned.
function Assert-HostedDriverVersion([string] $Said, [string] $Expected) {
    if ($Expected -cnotmatch '^[0-9]+\.[0-9]+\.[0-9]+$') { throw 'The expected version of the hosted driver is not a version' }
    if ($Said -cne "qvnusbdvb $Expected") { throw 'Packaged driver version mismatch' }
}

# Rejects builder paths in UTF-8, Latin-1 and UTF-16LE, including paths crossing a read boundary.
function Assert-NoBuilderPaths([string] $Stage, [string[]] $Prefixes) {
    $needles = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($prefix in @($Prefixes | Where-Object { $_ -and $_.Length -ge 4 })) {
        foreach ($variant in @($prefix, $prefix.Replace('\', '/'), $prefix.Replace('/', '\'))) { $null = $needles.Add($variant) }
    }
    $overlap = 0
    foreach ($needle in $needles) {
        $overlap = [Math]::Max($overlap, [Math]::Max([Text.Encoding]::UTF8.GetMaxByteCount($needle.Length), [Text.Encoding]::Unicode.GetMaxByteCount($needle.Length)) - 1)
    }
    $buffer = [byte[]]::new(65536 + $overlap)
    foreach ($file in Get-ChildItem -LiteralPath $Stage -Recurse -File -Force) {
        $stream = [IO.File]::OpenRead($file.FullName)
        try {
            $retained = 0
            while (($read = $stream.Read($buffer, $retained, 65536)) -gt 0) {
                $count = $retained + $read
                $texts = @([Text.Encoding]::UTF8.GetString($buffer, 0, $count), [Text.Encoding]::Latin1.GetString($buffer, 0, $count),
                    [Text.Encoding]::Unicode.GetString($buffer, 0, $count - ($count % 2)))
                if ($count -gt 1) { $texts += [Text.Encoding]::Unicode.GetString($buffer, 1, $count - 1 - (($count - 1) % 2)) }
                foreach ($needle in $needles) {
                    $comparison = if ($needle -match '^[A-Za-z]?:[/\\]|^[/\\]{2}') { [StringComparison]::OrdinalIgnoreCase } else { [StringComparison]::Ordinal }
                    foreach ($text in $texts) {
                        if ($text.Contains($needle, $comparison)) {
                            throw "A path of the building machine is in the package: $([IO.Path]::GetRelativePath($Stage, $file.FullName))"
                        }
                    }
                }
                $retained = [Math]::Min($count, $overlap)
                [Array]::Copy($buffer, $count - $retained, $buffer, 0, $retained)
            }
        } finally { $stream.Dispose() }
    }
}
function Read-TsduckProducerRevision([string] $RevisionFile, [string] $ExpectedRevision) {
    if ([string]::IsNullOrWhiteSpace($RevisionFile) -or -not (Test-Path -LiteralPath $RevisionFile -PathType Leaf)) {
        throw 'TSDuck producer revision file is required'
    }
    $revision = ([string](Get-Content -LiteralPath $RevisionFile -Raw)).Trim()
    if ($revision -cne $ExpectedRevision) { throw 'Unexpected TSDuck producer revision' }
    return $revision
}

function Get-DpkgInventory([string[]] $Lines) {
    $packages = [Collections.Generic.Dictionary[string,string]]::new([StringComparer]::Ordinal)
    foreach ($line in $Lines) {
        $fields = $line -split "`t", 3
        if ($fields.Count -ne 3 -or $fields[0].Length -ne 3) { throw 'Malformed package inventory' }
        if ($fields[0] -cne 'ii ') { continue }
        if ($fields[1] -cnotmatch '^[a-z0-9][a-z0-9+.-]*(?::[a-z0-9-]+)?$' -or
            [string]::IsNullOrWhiteSpace($fields[2]) -or $fields[2] -match '[\p{Cc}]' -or
            -not $packages.TryAdd($fields[1], $fields[2])) { throw 'Invalid or duplicate installed package' }
    }
    if ($packages.Count -eq 0) { throw 'Installed package inventory is empty' }
    $names = [string[]]@($packages.Keys)
    [Array]::Sort($names, [StringComparer]::Ordinal)
    foreach ($name in $names) { [ordered]@{name=$name;version=$packages[$name]} }
}

function Read-ElfRequirements([string[]] $DynamicLines, [string[]] $ProgramLines) {
    $needed = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($line in $DynamicLines) {
        if ($line -notmatch '\(NEEDED\)') { continue }
        if ($line -notmatch '\[([^\]]+)\]\s*$') { throw 'Malformed ELF DT_NEEDED entry' }
        $name = $Matches[1]
        if ($name -match '[/\\\s]' -or -not $needed.Add($name)) { throw "Unsupported ELF DT_NEEDED entry: $name" }
    }
    $interpreter = $null
    foreach ($line in $ProgramLines) {
        if ($line -notmatch 'Requesting program interpreter:') { continue }
        if ($interpreter -or $line -notmatch 'Requesting program interpreter:\s+(/[^\]]+)\]') { throw 'Malformed ELF interpreter' }
        $interpreter = $Matches[1]
    }
    return @{ Needed = [string[]]@($needed); Interpreter = $interpreter }
}

function Test-LinuxSystemLibrary([string] $Name) {
    return $Name -cmatch '^(lib(c|m|mvec|pthread|dl|rt|resolv|util|anl|nss_files|nss_dns)|ld-linux-(x86-64|aarch64))\.so\.[0-9]+$'
}

function Assert-ElfInterpreter($Requirements, [string] $Rid, [bool] $Executable) {
    $loaders = switch ($Rid) {
        'linux-x64' { @('/lib64/ld-linux-x86-64.so.2','/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2') }
        'linux-arm64' { @('/lib/ld-linux-aarch64.so.1','/lib/aarch64-linux-gnu/ld-linux-aarch64.so.1') }
        default { throw 'Unsupported ELF RID' }
    }
    if ($Executable -and -not $Requirements.Interpreter) { throw 'ELF executable has no program interpreter' }
    if ($Requirements.Interpreter -and $Requirements.Interpreter -cnotin $loaders) { throw 'Unrecognized ELF program interpreter' }
    return $loaders
}
function Resolve-ElfDependencies($Requirements, [string[]] $Lines, [string] $Rid, [bool] $Executable) {
    $loaders = @(Assert-ElfInterpreter $Requirements $Rid $Executable)
    $resolved = [Collections.Generic.Dictionary[string,string]]::new([StringComparer]::Ordinal)
    $loaderSeen = $false
    foreach ($line in $Lines) {
        $entry = $line.Trim()
        if (-not $entry) { continue }
        if ($entry -match '=>\s+not found') { throw "Unresolved ELF dependency: $entry" }
        if ($entry -match '^(\S+)\s+=>\s+(/.+?)\s+\(0x[0-9a-f]+\)$') {
            $name = $Matches[1]; $path = $Matches[2]
            if ($resolved.ContainsKey($name) -and $resolved[$name] -cne $path) { throw "Conflicting ELF dependency: $name" }
            $resolved[$name] = $path
            continue
        }
        if ($entry -match '^(/.+?)\s+\(0x[0-9a-f]+\)$') {
            if ($Matches[1] -cnotin $loaders) { throw 'Unmapped absolute ELF dependency' }
            $loaderSeen = $true
            # A library naming the loader, as thread-local storage does, is answered by the loader's own line.
            $loader = Split-Path $Matches[1] -Leaf
            if (-not $resolved.ContainsKey($loader)) { $resolved[$loader] = $Matches[1] }
            continue
        }
        if ($entry -match '^linux-vdso\.so\.1\s+\(0x[0-9a-f]+\)$') { continue }
        if ($entry -eq 'statically linked' -and $Requirements.Needed.Count -eq 0 -and -not $Requirements.Interpreter) { continue }
        throw 'Unrecognized ELF loader output'
    }
    if ($Requirements.Interpreter -and -not $loaderSeen) { throw 'ELF interpreter was not resolved' }
    foreach ($name in $Requirements.Needed) {
        if (-not $resolved.ContainsKey($name)) { throw "Missing ELF DT_NEEDED resolution: $name" }
        [ordered]@{name=$name;path=$resolved[$name];system=(Test-LinuxSystemLibrary $name)}
    }
}

function Assert-RelocatedElfClosure([object[]] $Dependencies, [string] $Stage) {
    $root = [IO.Path]::GetFullPath($Stage)
    foreach ($dependency in $Dependencies) {
        if ($dependency.system) { continue }
        $path = [IO.Path]::GetFullPath($dependency.path)
        if ([IO.Path]::GetRelativePath($root, $path) -cne $dependency.name -or
            -not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Relocated ELF dependency escapes the package: $($dependency.name)" }
    }
}

function Assert-NativeBridgeFile([string] $Staged, [string] $ProducerBuild, [string] $Name) {
    $relative = switch ($Name) {
        'qvn_tsduck_bridge.dll' {'src/adapters/tsduck/qvn_tsduck_bridge.dll'}
        'qvn_satip_bridge.dll' {'src/adapters/satip/qvn_satip_bridge.dll'}
        'libqvn_tsduck_bridge.dylib' {'src/adapters/tsduck/libqvn_tsduck_bridge.dylib'}
        default {throw 'Unknown native bridge producer'}
    }
    $producer = Join-Path $ProducerBuild $relative
    if (-not (Test-Path -LiteralPath $producer -PathType Leaf)) { throw "Verified bridge build output is missing: $Name" }
    Assert-SameNativeFile $Staged $producer $Name
}

Export-ModuleMember -Function Get-VersionSuffix,Get-WindowsEnvironment,Get-MacSigningArguments,Invoke-MacSigning,Read-NotarySubmission,Invoke-MacNotarization,Read-NativeMachine,Assert-NativeMachine,Invoke-NativeProbe,Assert-NativeBuildInfo,Test-WindowsOsLibrary,Test-DebugRuntimeName,Assert-SameNativeFile,Resolve-NativeRuntime,New-NativePackageStage,Remove-NativePackageStage,Complete-NativePackageStage,Get-GlibcRequirement,Assert-SystemFloor,Read-MachOLoadCommands,Test-MacSystemLibrary,Resolve-MachODependencies,Assert-RelocatedMachO,Resolve-WindowsRuntimeNotice,Assert-NativeManifest,Read-NativeBuildMetadata,Assert-NativeCheckout,Get-PinnedTsduckRevision,Read-TsduckProducerRevision,Get-DpkgInventory,Read-ElfRequirements,Test-LinuxSystemLibrary,Assert-ElfInterpreter,Resolve-ElfDependencies,Assert-RelocatedElfClosure,Assert-NativeBridgeFile,Assert-HostedDriverVersion,Assert-NoBuilderPaths
