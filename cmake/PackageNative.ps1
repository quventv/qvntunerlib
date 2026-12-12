[CmdletBinding()]
param(
    [Parameter(Mandatory)] [ValidateSet('win-x64','win-arm64','linux-x64','linux-arm64','osx-x64','osx-arm64')] [string] $Rid,
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $Output,
    [Parameter(Mandatory)] [ValidatePattern('^[0-9a-f]{40}$')] [string] $SourceCommit,
    [string[]] $RuntimeDirectory = @(),
    [string[]] $RuntimeFile = @(),
    [string[]] $LicenseDirectory = @(),
    [hashtable] $NamedLicenseDirectory = @{},
    [string] $Live555Source,
    [string] $Live555Copyright,
    [string] $BridgeBuild,
    [version] $MinimumGlibc = [version]'2.35',
    [version] $MinimumMacOS = [version]'14.0',
    [ValidatePattern('^sha256:[0-9a-f]{64}$')] [string] $ContainerDigest,
    [ValidatePattern('^sha256:[0-9a-f]{64}$')] [string] $ContainerImageId,
    [string] $TsduckForkRoot, [string] $TsduckRevisionFile,
    [string] $SigningIdentity, [string] $NotaryProfile,
    [string] $HostedDriver,
    # The version the driver at HostedDriverRevision says of itself, which the package checks, and its revision.
    [ValidatePattern('^[0-9]+\.[0-9]+\.[0-9]+$')] [string] $HostedDriverVersion,
    [ValidatePattern('^[0-9a-f]{40}$')] [string] $HostedDriverRevision,
    # The MSYS2 environment that built a Windows host; it names the runtime's licences and the machine of the bridges.
    [string] $WindowsEnvironment = 'UCRT64'
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'NativePackageContracts.psm1') -Force
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if (($SigningIdentity -or $NotaryProfile) -and -not $Rid.StartsWith('osx-')) { throw 'Distribution signing applies to macOS payloads' }
if ($NotaryProfile -and -not $SigningIdentity) { throw 'Notarization needs a signing identity' }
if ($Rid.StartsWith('osx-') -ne [bool]$HostedDriver) { throw 'The hosted tuner driver belongs to every macOS payload and to no other' }
if ([bool]$HostedDriver -and (-not $HostedDriverVersion -or -not $HostedDriverRevision)) { throw 'The hosted tuner driver needs its version and its revision' }
$Executable = (Resolve-Path -LiteralPath $Executable).Path
if (-not (Test-Path -LiteralPath $Executable -PathType Leaf)) { throw 'Executable is not a file' }
if (($Rid.StartsWith('win-') -ne $IsWindows) -or ($Rid.StartsWith('linux-') -ne $IsLinux) -or ($Rid.StartsWith('osx-') -ne $IsMacOS)) { throw 'RID does not match the packaging OS' }
Assert-NativeMachine $Executable $Rid
Assert-NativeCheckout $root $SourceCommit
$exeDirectory = Split-Path $Executable -Parent
$build = (Resolve-Path (Join-Path $exeDirectory '../..')).Path
$cache = Join-Path $build 'CMakeCache.txt'
$metadata = Read-NativeBuildMetadata $build
if ($metadata.SourceCommit -cne $SourceCommit) { throw 'Build provenance does not match SourceCommit' }
$productVersion = $metadata.Version
$bridgeMetadata = $null
$tsduckRevision = $null
$expectedTsduckRevision = Get-PinnedTsduckRevision
$windows = $null
if ($IsWindows) {
    $windows = Get-WindowsEnvironment $WindowsEnvironment
    if ($windows.Rid -cne $Rid) { throw "The $WindowsEnvironment environment builds $($windows.Rid), not $Rid" }
    if (-not $TsduckForkRoot) { throw 'TSDuck fork producer checkout is required' }
    $TsduckForkRoot = (Resolve-Path -LiteralPath $TsduckForkRoot).Path
    Assert-NativeCheckout $TsduckForkRoot $expectedTsduckRevision
    $tsduckRevision = (& git -C $TsduckForkRoot rev-parse HEAD).Trim()
    if ($LASTEXITCODE -ne 0 -or $tsduckRevision -cne $expectedTsduckRevision) { throw 'TSDuck producer revision mismatch' }
} else {
    $tsduckRevision = Read-TsduckProducerRevision $TsduckRevisionFile $expectedTsduckRevision
}
if (-not $IsLinux) {
    if (-not $BridgeBuild) { throw 'TSDuck bridge build provenance is required' }
    $BridgeBuild = (Resolve-Path -LiteralPath $BridgeBuild).Path
    $bridgeMetadata = Read-NativeBuildMetadata $BridgeBuild
    if ($bridgeMetadata.SourceCommit -cne $SourceCommit -or $bridgeMetadata.Version -cne $productVersion) {
        throw 'TSDuck bridge build does not match the host revision'
    }
}
$publishedFolder = Join-Path ([IO.Path]::GetFullPath($Output)) $Rid
$folder = New-NativePackageStage $publishedFolder
$published = $false
$previousLocale = $env:LC_ALL
$previousLibraryPath = $env:LD_LIBRARY_PATH
try {
    if ($IsLinux) { $env:LC_ALL = 'C'; $env:LD_LIBRARY_PATH = $null }
    $runtimeRoots = @($exeDirectory) + @($RuntimeDirectory | ForEach-Object {(Resolve-Path -LiteralPath $_).Path})
    $files = [Collections.Generic.Dictionary[string,string]]::new([StringComparer]::OrdinalIgnoreCase)
    $runtimeNames = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $pendingBinaries = [Collections.Generic.Queue[string]]::new()
    function Add-PackageFile([string] $Source, [string] $Name, [bool] $Inspect = $false, [bool] $Runtime = $false) {
        if ([string]::IsNullOrWhiteSpace($Name) -or [IO.Path]::IsPathRooted($Name) -or $Name -match '(^|/)\.\.?(/|$)|\\') { throw "Invalid package path: $Name" }
        $Source = (Resolve-Path -LiteralPath $Source).Path
        if (-not (Test-Path -LiteralPath $Source -PathType Leaf)) { throw "Missing package file: $Name" }
        if ($Inspect -or $Runtime) { $null = $runtimeNames.Add($Name) }
        if ($files.ContainsKey($Name)) {
            Assert-SameNativeFile $files[$Name] $Source $Name
            return
        }
        if ($Inspect) { Assert-NativeMachine $Source $Rid }
        $destination = Join-Path $folder $Name
        New-Item -ItemType Directory -Path (Split-Path $destination -Parent) -Force | Out-Null
        [IO.File]::Copy($Source, $destination, $false)
        if (-not $IsWindows -and $Inspect) {
            $mode = [IO.File]::GetUnixFileMode($Source) -band [IO.UnixFileMode]511
            # A package manager may install a library read-only; relocating it rewrites the copy.
            if ($IsMacOS) { $mode = $mode -bor [IO.UnixFileMode]::UserWrite }
            [IO.File]::SetUnixFileMode($destination, $mode)
        }
        $files.Add($Name, $Source)
        if ($Inspect) { $pendingBinaries.Enqueue($destination) }
    }
    function Find-Runtime([string] $Name) { Resolve-NativeRuntime $Name $runtimeRoots }
    $exeName = if ($IsWindows) {'qvntuner.exe'} else {'qvntuner'}
    Add-PackageFile $Executable $exeName $true
    $satipBridge = $false
    if ($IsWindows) {
        foreach ($name in @('qvn_tsduck_bridge.dll','tsduck.dll','tscore.dll')) {
            $path = Find-Runtime $name
            if (-not $path) { throw "Missing required Windows runtime: $name" }
            if ($name -ceq 'qvn_tsduck_bridge.dll') {
                Assert-NativeBridgeFile $path $BridgeBuild $name
            } else {
                Assert-SameNativeFile $path (Join-Path $TsduckForkRoot "bin/Release-$($windows.MsvcPlatform)/$name") $name
            }
            Add-PackageFile $path $name $true
        }
        if (Select-String -LiteralPath $cache -Pattern '^QVN_SATIP_BRIDGE_DIR:PATH=.+$' -Quiet) {
            $satip = Find-Runtime 'qvn_satip_bridge.dll'
            if (-not $satip) { throw 'Missing configured SAT>IP bridge' }
            Assert-NativeBridgeFile $satip $BridgeBuild 'qvn_satip_bridge.dll'
            Add-PackageFile $satip 'qvn_satip_bridge.dll' $true
            $satipBridge = $true
        }
        $hdhr = Find-Runtime 'hdhomerun.dll'
        if (-not $hdhr) { $hdhr = Find-Runtime 'libhdhomerun.dll' }
        if (-not $hdhr) { throw 'Missing replaceable libhdhomerun DLL' }
        Add-PackageFile $hdhr (Split-Path $hdhr -Leaf) $true
        $sdk = Find-Runtime 'sentry.dll'
        if ($sdk) { Add-PackageFile $sdk 'sentry.dll' $true }
        $configs = @(Get-ChildItem -LiteralPath $exeDirectory -File | Where-Object Name -match '^ts(?:core|duck)\..+\.(xml|names)$')
        if ($configs.Count -eq 0) { throw 'Missing TSDuck runtime configuration files' }
        foreach ($config in $configs) { Add-PackageFile $config.FullName $config.Name $false $true }
    }
    if ($IsMacOS) {
        $bridge = Find-Runtime 'libqvn_tsduck_bridge.dylib'
        if (-not $bridge) { throw 'Missing required macOS runtime: libqvn_tsduck_bridge.dylib' }
        Assert-NativeBridgeFile $bridge $BridgeBuild 'libqvn_tsduck_bridge.dylib'
        Add-PackageFile $bridge 'libqvn_tsduck_bridge.dylib' $true
        $HostedDriver = (Resolve-Path -LiteralPath $HostedDriver).Path
        Add-PackageFile (Join-Path $HostedDriver 'qvnusbdvb') 'qvnusbdvb' $true
        Add-PackageFile (Join-Path $HostedDriver 'LICENSE') 'licenses/qvnusbdvb/LICENSE'
        # What the program takes from webcamd and the libusb linked into it keep their own notices.
        Add-PackageFile (Join-Path $HostedDriver 'webcamd.txt') 'licenses/qvnusbdvb/webcamd.txt'
        Add-PackageFile (Join-Path $HostedDriver 'libusb-COPYING') 'licenses/qvnusbdvb/libusb-COPYING'
        Add-PackageFile (Join-Path $HostedDriver 'qvnusbdvb-source.tar.gz') 'sources/qvnusbdvb-source.tar.gz'
    }
    foreach ($file in $RuntimeFile) { Add-PackageFile $file (Split-Path $file -Leaf) $true }
    function Read-MachO([string] $Binary) {
        $commands = @(& otool -l $Binary 2>&1)
        if ($LASTEXITCODE -ne 0) { throw "Cannot inspect Mach-O load commands: $(Split-Path $Binary -Leaf)" }
        return Read-MachOLoadCommands $commands
    }
    function Inspect-Elf([string] $Binary, [bool] $Executable) {
        $dynamic = @(& readelf -d $Binary 2>&1)
        if ($LASTEXITCODE -ne 0) { throw 'Cannot inspect ELF DT_NEEDED' }
        $program = @(& readelf -l $Binary 2>&1)
        if ($LASTEXITCODE -ne 0) { throw 'Cannot inspect ELF interpreter' }
        $requirements = Read-ElfRequirements $dynamic $program
        $null = Assert-ElfInterpreter $requirements $Rid $Executable
        $paths = @(& ldd $Binary 2>&1)
        if ($LASTEXITCODE -ne 0) { throw 'Cannot resolve ELF dependencies' }
        return @{Requirements=$requirements;Dependencies=@(Resolve-ElfDependencies $requirements $paths $Rid $Executable)}
    }
    if ($IsWindows) {
        # The tool the build itself read imports with: GNU objdump under GCC, LLVM's under clang.
        $objdump = (Select-String -LiteralPath $cache -Pattern '^CMAKE_OBJDUMP:FILEPATH=(.+)$' | Select-Object -First 1).Matches.Groups[1].Value
        if (-not $objdump -or -not (Test-Path -LiteralPath $objdump -PathType Leaf)) { throw 'The host build names no objdump' }
    }
    while ($pendingBinaries.Count -gt 0) {
        $binary = $pendingBinaries.Dequeue()
        if ($IsWindows) {
            $dependencies = & $objdump -p $binary 2>&1
            if ($LASTEXITCODE -ne 0) { throw "Cannot inspect $binary" }
            foreach ($line in $dependencies) {
                if ($line -notmatch 'DLL Name:\s*(\S+)') { continue }
                $name = $Matches[1]
                if (Test-DebugRuntimeName $name) { throw "Debug runtime is not distributable: $name" }
                if (Test-WindowsOsLibrary $name) { continue }
                $path = Find-Runtime $name
                if (-not $path) { throw "Unresolved runtime DLL: $name" }
                Add-PackageFile $path $name $true
            }
        } elseif ($IsLinux) {
            $elf = Inspect-Elf $binary ((Split-Path $binary -Leaf) -ceq $exeName)
            foreach ($dependency in $elf.Dependencies) {
                if (-not $dependency.system) { Add-PackageFile $dependency.path $dependency.name $true }
            }
        } else {
            # References are read before anything is rewritten, and resolved from where the file came.
            $source = $files[[IO.Path]::GetRelativePath($folder, $binary)]
            foreach ($dependency in Resolve-MachODependencies (Read-MachO $binary) $source $runtimeRoots) {
                Add-PackageFile $dependency.path $dependency.name $true
            }
        }
    }
    if ($IsMacOS) {
        # A build that misses the producer's prefix links an installed TSDuck without saying so.
        if (-not $env:TSDUCK) { throw 'TSDUCK must name the producer prefix' }
        foreach ($name in 'libtscore.dylib','libtsduck.dylib') {
            if (-not $files.ContainsKey($name)) { throw "Missing required macOS runtime: $name" }
            Assert-SameNativeFile $files[$name] (Join-Path $env:TSDUCK "lib/$name") $name
        }
    }
    $requiredGlibc = [version]'0.0'
    $requiredMacOS = [version]'0.0'
    if ($IsLinux) {
        foreach ($name in $runtimeNames | Where-Object {$_ -eq $exeName -or $_ -match '\.so($|\.)'}) {
            $binary = Join-Path $folder $name
            & patchelf --set-rpath '$ORIGIN' $binary
            if ($LASTEXITCODE -ne 0) { throw "Cannot relocate $name" }
        }
        foreach ($name in $runtimeNames | Where-Object {$_ -eq $exeName -or $_ -match '\.so($|\.)'}) {
            $binary = Join-Path $folder $name
            $versions = & readelf --version-info $binary 2>&1
            if ($LASTEXITCODE -ne 0) { throw "Cannot inspect ELF symbol versions: $name" }
            $elf = Inspect-Elf $binary ($name -ceq $exeName)
            Assert-RelocatedElfClosure $elf.Dependencies $folder
            $required = Get-GlibcRequirement $versions
            if ('libc.so.6' -cin $elf.Requirements.Needed -and $required -eq [version]'0.0') { throw 'Missing required glibc symbol versions' }
            if ($required -gt $requiredGlibc) { $requiredGlibc = $required }
        }
        Assert-SystemFloor 'glibc' $requiredGlibc $MinimumGlibc
        if (-not $files.ContainsKey('libhdhomerun.so')) { throw 'Missing replaceable libhdhomerun.so' }
    } elseif ($IsMacOS) {
        foreach ($name in $runtimeNames | Where-Object {$_ -in $exeName, 'qvnusbdvb' -or $_ -like '*.dylib'}) {
            $binary = Join-Path $folder $name
            $commands = Read-MachO $binary
            $changes = @()
            if ($commands.Id) { $changes += '-id', "@loader_path/$name" }
            foreach ($reference in $commands.Dependencies) {
                if (-not (Test-MacSystemLibrary $reference)) { $changes += '-change', $reference, "@loader_path/$(Split-Path $reference -Leaf)" }
            }
            foreach ($runPath in $commands.RunPaths | Select-Object -Unique) { $changes += '-delete_rpath', $runPath }
            if ($changes.Count -gt 0) {
                # Both tools announce the signature they invalidate or replace; only a failure is worth reading.
                $said = & install_name_tool @changes $binary 2>&1
                if ($LASTEXITCODE -ne 0) { throw "Cannot relocate ${name}: $said" }
            }
            Invoke-MacSigning $binary $SigningIdentity
            $relocated = Read-MachO $binary
            Assert-RelocatedMachO $relocated $name $folder
            if ($relocated.MinimumSystem -gt $requiredMacOS) { $requiredMacOS = $relocated.MinimumSystem }
        }
        Assert-SystemFloor 'macOS' $requiredMacOS $MinimumMacOS
        if (-not $files.ContainsKey('libhdhomerun.dylib')) { throw 'Missing replaceable libhdhomerun.dylib' }
    }
    foreach ($name in @('LICENSE','NOTICE','THIRD_PARTY.md')) { Add-PackageFile (Join-Path $root $name) $name }
    Add-PackageFile (Join-Path $build '_deps/httplib-src/LICENSE') 'licenses/cpp-httplib/LICENSE'
    $sourceName = 'libhdhomerun_20261204.tgz'
    $sourceArchive = Join-Path $build "_deps/libhdhomerun-tmp/$sourceName"
    if ((Get-FileHash -LiteralPath $sourceArchive -Algorithm SHA256).Hash.ToLowerInvariant() -ne '75882951e4be9f558ad43706f2818cf1e87ba4fb46b01b468f5401d6a3e1bc11') { throw 'libhdhomerun corresponding source checksum mismatch' }
    Add-PackageFile $sourceArchive "sources/$sourceName"
    Add-PackageFile (Join-Path $PSScriptRoot 'PatchHdHomeRun.cmake') 'sources/libhdhomerun-PatchHdHomeRun.cmake'
    Add-PackageFile (Join-Path $build '_deps/libhdhomerun-src/LICENSE') 'licenses/libhdhomerun/LICENSE'
    $live555 = Select-String -LiteralPath $cache -Pattern '^unofficial-live555_DIR:PATH=(.+)$' | Select-Object -First 1
    $nativeLive555 = $live555 -and -not $live555.Matches[0].Groups[1].Value.EndsWith('-NOTFOUND')
    if ($nativeLive555 -or $satipBridge) {
        if (-not $Live555Copyright -and $nativeLive555) {
            $Live555Copyright = Join-Path (Split-Path $live555.Matches[0].Groups[1].Value -Parent) 'live555/copyright'
        }
        if (-not $Live555Copyright) { throw 'LIVE555 copyright notice required for the SAT>IP bridge' }
        Add-PackageFile $Live555Copyright 'licenses/live555/copyright'
        $sourceDirectory = Join-Path $root 'third-party/live555'
        $liveMetadata = Get-Content -LiteralPath (Join-Path $sourceDirectory 'VERSION.json') -Raw | ConvertFrom-Json -AsHashtable
        if (-not $Live555Source) { $Live555Source = Join-Path $sourceDirectory $liveMetadata.archive }
        if ((Get-FileHash -LiteralPath $Live555Source -Algorithm SHA512).Hash.ToLowerInvariant() -cne $liveMetadata.sha512) { throw 'LIVE555 corresponding source checksum mismatch' }
        Add-PackageFile $Live555Source "sources/$($liveMetadata.archive)"
        Add-PackageFile (Join-Path $sourceDirectory 'VERSION.json') 'third-party/live555/VERSION.json'
        foreach ($name in $liveMetadata.licenseSha256.Keys) {
            $text = Join-Path $sourceDirectory $name
            if ((Get-FileHash -LiteralPath $text -Algorithm SHA256).Hash.ToLowerInvariant() -cne $liveMetadata.licenseSha256[$name]) { throw "LIVE555 licence checksum mismatch: $name" }
            Add-PackageFile $text "licenses/live555/$name"
        }
    }
    if ($IsWindows) {
        $tsduck = if ($env:TSDUCK) {$env:TSDUCK} else {Join-Path $env:ProgramFiles 'TSDuck'}
        foreach ($name in @('LICENSE.txt','OTHERS.txt')) { Add-PackageFile (Join-Path $tsduck $name) "licenses/tsduck/$name" }
        Add-PackageFile (Join-Path $root 'third-party/msvc-redist/NOTICE.txt') 'licenses/msvc-redist/NOTICE.txt'
    } else {
        $prefix = if ($env:TSDUCK) {$env:TSDUCK} else {'/usr'}
        $configDirectory = Join-Path $prefix 'share/tsduck'
        $configs = @(Get-ChildItem -LiteralPath $configDirectory -File | Where-Object Name -match '^ts(?:core|duck)\..+\.(xml|names)$')
        if ($configs.Count -eq 0) { throw 'Missing TSDuck runtime configuration files' }
        foreach ($config in $configs) { Add-PackageFile $config.FullName $config.Name $false $true }
        foreach ($name in @('LICENSE.txt','OTHERS.txt')) {
            $candidates = @((Join-Path $prefix "share/doc/tsduck/$name"),(Join-Path $prefix $name),(Join-Path $prefix "share/tsduck/$name"))
            $license = $candidates | Where-Object {Test-Path -LiteralPath $_ -PathType Leaf} | Select-Object -First 1
            if (-not $license) { throw "Missing TSDuck licence notice: $name" }
            Add-PackageFile $license "licenses/tsduck/$name"
        }
    }
    function Add-LicenseDirectory([string] $Component, [string] $Directory) {
        if ($Component -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$') { throw "Invalid licence component: $Component" }
        $Directory = (Resolve-Path -LiteralPath $Directory).Path
        $notices = @(Get-ChildItem -LiteralPath $Directory -File | Where-Object Name -match '^(copyright|licen[cs]e|notice|copying)(?:[._-].+|[0-9]+)?$')
        if ($notices.Count -eq 0) { throw "Missing licence notice: $Component" }
        foreach ($notice in $notices) { Add-PackageFile $notice.FullName "licenses/$Component/$($notice.Name)" }
    }
    foreach ($directory in $LicenseDirectory) { Add-LicenseDirectory (Split-Path $directory -Leaf) $directory }
    foreach ($component in $NamedLicenseDirectory.Keys) { Add-LicenseDirectory $component $NamedLicenseDirectory[$component] }

    function Resolve-UnixRuntimeNotice([string] $Name) {
        if ($Name -ceq 'qvntuner') { return 'LICENSE' }
        if ($Name -match '^libts(core|duck)\.|^ts(core|duck)\..+\.(xml|names)$') { return 'licenses/tsduck/LICENSE.txt' }
        if ($Name -match '^libhdhomerun\.') { return 'licenses/libhdhomerun/LICENSE' }
        if ($Name -match '^libsentry\.') { return 'licenses/sentry-native/copyright' }
        if ($IsMacOS) {
            if ($Name -ceq 'libqvn_tsduck_bridge.dylib') { return 'LICENSE' }
            if ($Name -ceq 'qvnusbdvb') { return 'licenses/qvnusbdvb/LICENSE' }
            if ($Name -match '^lib(crypto|ssl)\..*dylib$') { return 'licenses/openssl-runtime/LICENSE.txt' }
        }
        if ($Name -match '^libstdc\+\+\.so') { return 'licenses/libstdcxx/copyright' }
        if ($Name -match '^libgcc_s\.so') { return 'licenses/libgcc/copyright' }
        if (-not $IsLinux) { throw "No licence mapping for runtime: $Name" }
        $source = $files[$Name]
        $owners = @(& dpkg-query -S $source 2>$null)
        if ($LASTEXITCODE -ne 0) {
            $resolved = (& readlink -f $source).Trim()
            $owners = @(& dpkg-query -S $resolved 2>$null)
        }
        if ($LASTEXITCODE -ne 0 -or $owners.Count -ne 1 -or $owners[0] -notmatch '^([^:]+)(?::[^:]+)?:\s') {
            throw "No package licence ownership for runtime: $Name"
        }
        $package = $Matches[1]
        $component = $package -replace '[^A-Za-z0-9._-]','_'
        $notice = "licenses/system-$component/copyright"
        Add-PackageFile "/usr/share/doc/$package/copyright" $notice
        return $notice
    }
    $closureNotices = [Collections.Generic.Dictionary[string,string]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($name in $runtimeNames) {
        $notice = if ($IsWindows) {Resolve-WindowsRuntimeNotice $name $windows.LicencePrefix} else {Resolve-UnixRuntimeNotice $name}
        if (-not $files.ContainsKey($notice)) { throw "Missing runtime licence notice: $name -> $notice" }
        $closureNotices.Add($name, $notice)
    }

    $packaged = Join-Path $folder $exeName
    if ((Invoke-NativeProbe $packaged '--version') -cne "qvntuner $productVersion") { throw 'Packaged product version mismatch' }
    Assert-NativeBuildInfo (Invoke-NativeProbe $packaged '--build-info') $productVersion $SourceCommit
    if ((Invoke-NativeProbe $packaged '--check-runtime') -cne 'runtime ready') { throw 'Packaged backend runtime probe failed' }
    if ($IsMacOS) { Assert-HostedDriverVersion (Invoke-NativeProbe (Join-Path $folder 'qvnusbdvb') '--version') $HostedDriverVersion }
    if (Get-ChildItem -LiteralPath $folder -Recurse -File | Where-Object Name -match '^crashpad_handler') { throw 'Crashpad must not be packaged' }
    # The tree and the build folder name the builder; on macOS so do the folders the runtime came from and the system's folders of a user and of a run.
    $builderPaths = @($root, $build)
    # Linux builds in /src, which names no one: only the folder of a person does.
    if ($IsLinux) {
        $builderPaths = @('/home/', '/root/')
        # A runner whose home is elsewhere, such as /var/lib/jenkins, names someone too; a system folder or a bare / does not.
        if ($env:HOME -cmatch '^/[^/]+/[^/]+' -and $env:HOME -cnotmatch '^/(usr|tmp|opt|etc|bin|lib|src|work|var/tmp)(/|$)' -and $env:HOME -cnotmatch '^/(home|root)(/|$)') {
            $builderPaths += $env:HOME.TrimEnd('/') + '/'
        }
    }
    if ($IsMacOS) { $builderPaths += $runtimeRoots + @('/Users/', '/private/tmp/', '/var/folders/') }
    if ($IsWindows) { $builderPaths += @($env:USERPROFILE, ':\Users\') }
    Assert-NoBuilderPaths $folder $builderPaths
    $submission = if ($NotaryProfile) { Invoke-MacNotarization $folder $NotaryProfile }
    $names = [string[]]@($files.Keys)
    [Array]::Sort($names, [StringComparer]::Ordinal)
    $baseline = (Get-Content -LiteralPath (Join-Path $root 'vcpkg.json') -Raw | ConvertFrom-Json).'builtin-baseline'
    if ($baseline -cnotmatch '^[0-9a-f]{40}$') { throw 'Invalid vcpkg baseline' }
    $tools = [ordered]@{ compiler=$metadata.Compiler; cmake=$metadata.CMake; vcpkgBaseline=$baseline;
        containerBaseDigest= $(if ($ContainerDigest) {$ContainerDigest} else {$null});
        containerImageId= $(if ($ContainerImageId) {$ContainerImageId} else {$null}) }
    if ($IsLinux -and $ContainerDigest) {
        $inventory = @(& dpkg-query -W '-f=${db:Status-Abbrev}\t${binary:Package}\t${Version}\n')
        if ($LASTEXITCODE -ne 0) { throw 'Cannot establish installed package provenance' }
        $tools.installedPackages = @(Get-DpkgInventory $inventory)
    }
    if ($bridgeMetadata) { $tools.bridgeCompiler = $bridgeMetadata.Compiler }
    $tools.tsduckRevision = $tsduckRevision
    if ($IsMacOS) { $tools.hostedDriver = [ordered]@{ version=$HostedDriverVersion; revision=$HostedDriverRevision } }
    $manifest = [ordered]@{schema=1;repository='https://github.com/quventv/qvntunerlib';rid=$Rid;sourceCommit=$SourceCommit;
        version=$productVersion;apiVersion=1;tools=$tools;files=@();closure=@()}
    if ($IsLinux) {
        $manifest.minimumGlibc = $MinimumGlibc.ToString()
        $manifest.requiredGlibc = $requiredGlibc.ToString()
    }
    if ($IsMacOS) {
        $manifest.minimumMacOS = $MinimumMacOS.ToString()
        $manifest.requiredMacOS = $requiredMacOS.ToString()
        $manifest.signature = $(if ($SigningIdentity) {'developer-id'} else {'ad-hoc'})
        if ($submission) { $manifest.notarization = $submission }
    }
    foreach ($name in $names) {
        $path = Join-Path $folder $name
        $digest = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
        $manifest.files += [ordered]@{path=$name;size=(Get-Item -LiteralPath $path).Length;sha256=$digest}
        if ($closureNotices.ContainsKey($name)) {
            $manifest.closure += [ordered]@{path=$name;sha256=$digest;licence=$closureNotices[$name]}
        }
    }
    $manifest | ConvertTo-Json -Depth 7 | Set-Content -LiteralPath (Join-Path $folder 'manifest.json') -Encoding utf8
    Assert-NativeManifest $folder ([string[]]@($runtimeNames))
    Complete-NativePackageStage $folder $publishedFolder
    $published = $true
    Write-Output $publishedFolder
} finally {
    if ($IsLinux) { $env:LC_ALL = $previousLocale; $env:LD_LIBRARY_PATH = $previousLibraryPath }
    if (-not $published) { Remove-NativePackageStage $folder $publishedFolder }
}
