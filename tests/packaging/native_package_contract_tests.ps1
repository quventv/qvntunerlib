<#
.SYNOPSIS
Proves the contracts of the native package scripts against hostile packages.
.PARAMETER Module
The module of the contracts under test.
.PARAMETER Work
A folder that exists, where the fixtures are made and removed.
.PARAMETER Git
The git executable, when the runner narrowed PATH.
#>
param([Parameter(Mandatory)] [string] $Module, [Parameter(Mandatory)] [string] $Work, [string] $Git)
$ErrorActionPreference = 'Stop'
# The packaging contracts read git from PATH, which a test runner may have narrowed.
if ($Git) { $env:PATH = (Split-Path $Git -Parent) + [IO.Path]::PathSeparator + $env:PATH }
Import-Module $Module -Force
$identityScript = Join-Path $PSScriptRoot '../support/process_identity.ps1'
. $identityScript
$parent = (Resolve-Path -LiteralPath $Work).Path
$fixture = Join-Path $parent ('package-contract-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $fixture | Out-Null
$cases = 0
<#
.SYNOPSIS
Fails the run when a condition does not hold.
.PARAMETER Condition
The condition.
.PARAMETER Message
What the failure says.
#>
function Require([bool] $Condition, [string] $Message) {
    if (-not $Condition) { throw $Message }
}
<#
.SYNOPSIS
Proves that an action refuses, and counts the case.
.PARAMETER Action
The action, which must throw.
.PARAMETER Name
The hostile case, for the failure message.
.PARAMETER Expected
A pattern the refusal must match; empty for any refusal.
#>
function Refuses([scriptblock] $Action, [string] $Name, [string] $Expected = '') {
    $refused = $false
    try { & $Action | Out-Null } catch {
        if ($Expected -and $_.Exception.Message -notmatch $Expected) { throw "Wrong refusal for $($Name): $($_.Exception.Message)" }
        $refused = $true
    }
    Require $refused "Accepted hostile package case: $Name"
    $script:cases++
}
<#
.SYNOPSIS
Describes a staged file the way a manifest does.
.PARAMETER Stage
The folder of the stage.
.PARAMETER Name
The name of the file.
.OUTPUTS
The path, size and digest of the file.
#>
function Entry([string] $Stage, [string] $Name) {
    $path = Join-Path $Stage $Name
    return [ordered]@{path=$Name; size=(Get-Item -LiteralPath $path).Length;
        sha256=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()}
}
try {
    $pe = [byte[]]::new(128)
    $pe[0]=0x4d; $pe[1]=0x5a
    [BitConverter]::GetBytes([uint32]64).CopyTo($pe, 60)
    [BitConverter]::GetBytes([uint32]0x4550).CopyTo($pe, 64)
    [BitConverter]::GetBytes([uint16]0x8664).CopyTo($pe, 68)
    [BitConverter]::GetBytes([uint16]2).CopyTo($pe, 84)
    [BitConverter]::GetBytes([uint16]0x20b).CopyTo($pe, 88)
    $peFile=Join-Path $fixture 'pe.exe'
    [IO.File]::WriteAllBytes($peFile,$pe)
    Assert-NativeMachine $peFile 'win-x64'; $cases++
    Refuses {Assert-NativeMachine $peFile 'win-arm64'} 'PE machine'
    [BitConverter]::GetBytes([uint32]4096).CopyTo($pe,60)
    [IO.File]::WriteAllBytes($peFile,$pe)
    Refuses {Read-NativeMachine $peFile} 'PE offset'
    & {
        [BitConverter]::GetBytes([uint32]64).CopyTo($pe,60)
        [IO.File]::WriteAllBytes($peFile,$pe)
        $folder = Join-Path $fixture 'inspected-package'
        $Rid = 'win-x64'
        $files = [Collections.Generic.Dictionary[string,string]]::new([StringComparer]::OrdinalIgnoreCase)
        $runtimeNames = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
        $pendingBinaries = [Collections.Generic.Queue[string]]::new()
        $tokens = $null; $errors = $null
        $script = [Management.Automation.Language.Parser]::ParseFile((Join-Path (Split-Path $Module -Parent) 'PackageNative.ps1'), [ref]$tokens, [ref]$errors)
        $definitions = @($script.FindAll({
            param($node)
            $node -is [Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -ceq 'Add-PackageFile'
        }, $true))
        Require ($errors.Count -eq 0 -and $definitions.Count -eq 1) 'Cannot resolve production package file function'
        . ([scriptblock]::Create($definitions[0].Extent.Text))
        Add-PackageFile $peFile 'qvntuner.exe' $true
        Add-PackageFile $peFile 'qvntuner.exe' $true
        $staged = Join-Path $folder 'qvntuner.exe'
        Require ($pendingBinaries.Count -eq 1 -and $pendingBinaries.Peek() -ceq $staged) 'Inspected package file was not queued exactly once'
        Require ($files.Count -eq 1 -and $runtimeNames.Contains('qvntuner.exe')) 'Inspected file missing from the runtime index'
        Assert-SameNativeFile $staged $peFile 'qvntuner.exe'
    }
    $cases++
    $elf=[byte[]]::new(64)
    $elf[0]=0x7f; $elf[1]=0x45; $elf[2]=0x4c; $elf[3]=0x46; $elf[4]=2; $elf[5]=1; $elf[6]=1; $elf[18]=62
    $elfFile=Join-Path $fixture 'elf'
    [IO.File]::WriteAllBytes($elfFile,$elf)
    Assert-NativeMachine $elfFile 'linux-x64'; $cases++
    Refuses {Assert-NativeMachine $elfFile 'linux-arm64'} 'ELF machine'
    $elf[4]=1; [IO.File]::WriteAllBytes($elfFile,$elf)
    Refuses {Read-NativeMachine $elfFile} 'ELF class'

    $macho=[byte[]]::new(32)
    [BitConverter]::GetBytes([uint32]0xfeedfacfL).CopyTo($macho,0)
    [BitConverter]::GetBytes([uint32]0x0100000c).CopyTo($macho,4)
    $machoFile=Join-Path $fixture 'macho'
    [IO.File]::WriteAllBytes($machoFile,$macho)
    Assert-NativeMachine $machoFile 'osx-arm64'; $cases++
    Refuses {Assert-NativeMachine $machoFile 'osx-x64'} 'Mach-O machine'
    Refuses {Assert-NativeMachine $machoFile 'linux-arm64'} 'Mach-O on Linux'
    $fat=[byte[]](0xca,0xfe,0xba,0xbe, 0,0,0,1, 0x01,0,0,0x0c) + [byte[]]::new(16)
    [IO.File]::WriteAllBytes($machoFile,$fat)
    Assert-NativeMachine $machoFile 'osx-arm64'; $cases++
    Refuses {Assert-NativeMachine $machoFile 'osx-x64'} 'single universal slice of another machine'
    $fat[7]=2; [IO.File]::WriteAllBytes($machoFile,$fat)
    Refuses {Read-NativeMachine $machoFile} 'two universal slices' 'Unsupported universal Mach-O'
    [IO.File]::WriteAllBytes($machoFile,$fat[0..23])
    Refuses {Read-NativeMachine $machoFile} 'cut universal header' 'Truncated universal'

    <#
    .SYNOPSIS
    Writes the lines `otool -l` prints for one load command.
    .PARAMETER Command
    The command.
    .PARAMETER Field
    The field that carries the text.
    .PARAMETER Value
    The text.
    #>
    function Load([string] $Command, [string] $Field, [string] $Value) {
        @("Load command 1", "          cmd $Command", "      cmdsize 56", "         $Field $Value (offset 24)")
    }
    $built = @('Load command 0','          cmd LC_BUILD_VERSION','      cmdsize 32',' platform 1','    minos 14.0','      sdk 27.0','   ntools 1')
    $segment = @('          cmd LC_SEGMENT_64','  sectname __text','   segname __TEXT')
    $lines = $built + $segment + (Load 'LC_ID_DYLIB' 'name' '/prefix/lib/libown.dylib') +
        (Load 'LC_LOAD_DYLINKER' 'name' '/usr/lib/dyld') + (Load 'LC_LOAD_DYLIB' 'name' '@rpath/libbeside.dylib') +
        (Load 'LC_LOAD_WEAK_DYLIB' 'name' '/usr/lib/libSystem.B.dylib') + (Load 'LC_RPATH' 'path' '@loader_path/../other')
    $commands = Read-MachOLoadCommands $lines
    Require ($commands.Id -ceq '/prefix/lib/libown.dylib' -and $commands.MinimumSystem -eq [version]'14.0') 'Mach-O identity or floor lost'; $cases++
    Require (($commands.Dependencies -join ',') -ceq '@rpath/libbeside.dylib,/usr/lib/libSystem.B.dylib') 'Mach-O dependencies include the loader or the identity'; $cases++
    Require (($commands.RunPaths -join ',') -ceq '@loader_path/../other') 'Mach-O run path lost'; $cases++
    Refuses {Read-MachOLoadCommands @(Load 'LC_ID_DYLIB' 'name' '/a')} 'no deployment target' 'deployment target'
    Refuses {Read-MachOLoadCommands ($built + $built)} 'two deployment targets' 'deployment target'
    Refuses {Read-MachOLoadCommands ($built -replace 'platform 1','platform 2')} 'another Apple platform' 'deployment target'

    Require (Test-MacSystemLibrary '/System/Library/Frameworks/Security.framework/Versions/A/Security') 'System framework refused'; $cases++
    Require (-not (Test-MacSystemLibrary '/usr/lib/../local/lib/libx.dylib')) 'Traversal out of the system accepted'; $cases++
    Require (-not (Test-MacSystemLibrary '/usr/local/lib/libx.dylib')) 'Local library taken for the system'; $cases++
    Require (-not (Test-MacSystemLibrary '/opt/homebrew/lib/libx.dylib')) 'Package manager library taken for the system'; $cases++

    $from = Join-Path $fixture 'mac/bin'; $runPath = Join-Path $fixture 'mac/other'; $named = Join-Path $fixture 'mac/named'
    New-Item -ItemType Directory -Path $from,$runPath,$named -Force | Out-Null
    Set-Content -LiteralPath (Join-Path $runPath 'libbeside.dylib') 'run path copy'
    Set-Content -LiteralPath (Join-Path $named 'libbeside.dylib') 'named copy'
    $source = Join-Path $from 'libown.dylib'
    $resolved = @(Resolve-MachODependencies $commands $source @($named))
    Require ($resolved.Count -eq 1 -and $resolved[0].name -ceq 'libbeside.dylib' -and
        (Get-Content -LiteralPath $resolved[0].path -Raw).Trim() -ceq 'run path copy') 'A run path does not come before the named directories'; $cases++
    $bare = Read-MachOLoadCommands ($built + (Load 'LC_LOAD_DYLIB' 'name' '@rpath/libbeside.dylib'))
    Require ((@(Resolve-MachODependencies $bare $source @($named))[0].path) -ceq (Join-Path $named 'libbeside.dylib')) 'Named directory not searched'; $cases++
    Refuses {Resolve-MachODependencies $bare $source @($named,$runPath)} 'two different libraries of one name' 'Conflicting dependency'
    Refuses {Resolve-MachODependencies $bare $source @()} 'unresolved run path name' 'Unresolved Mach-O dependency'
    foreach ($hostile in '@executable_path/libx.dylib','libx.dylib','/nowhere/libx.dylib','/opt/x.framework/x') {
        $one = Read-MachOLoadCommands ($built + (Load 'LC_LOAD_DYLIB' 'name' $hostile))
        Refuses {Resolve-MachODependencies $one $source @($named)} "reference $hostile"
    }

    Require (((Get-MacSigningArguments '') -join '|') -ceq '--force|--sign|-') 'A payload without an identity is not signed ad hoc'; $cases++
    Require (((Get-MacSigningArguments 'Developer ID Application: Example') -join '|') -ceq
        '--force|--sign|Developer ID Application: Example|--timestamp|--options|runtime') 'A distribution signature lacks the timestamp or the hardened runtime'; $cases++
    $signing = @{ calls = 0 }
    Invoke-MacSigning '/x/libx.dylib' 'identity' { $signing.calls++; @{Code = [int]($signing.calls -lt 3); Said = 'The timestamp service is not available.'} }
    Require ($signing.calls -eq 3) 'A timestamp refusal is not asked again'; $cases++
    $signing.calls = 0
    Refuses {Invoke-MacSigning '/x/libx.dylib' 'identity' { $signing.calls++; @{Code = 1; Said = 'no identity found'} }} 'identity that is absent' 'Cannot sign libx\.dylib: no identity found'
    Require ($signing.calls -eq 1) 'A refusal other than the timestamp is repeated'; $cases++
    Refuses {Invoke-MacSigning '/x/libx.dylib' 'identity' { @{Code = 1; Said = 'timestamp was expected'} }} 'timestamp refused every time' 'Cannot sign'
    $submission = '0f6b7c2e-1111-2222-3333-444455556666'
    Require ((Read-NotarySubmission "{`"id`":`"$submission`",`"status`":`"Accepted`"}") -ceq $submission) 'An accepted submission is not named'; $cases++
    Refuses {Read-NotarySubmission "{`"id`":`"$submission`",`"status`":`"Invalid`"}"} 'refused submission' "status 'Invalid', submission '$submission'"
    Refuses {Read-NotarySubmission '{"status":"Accepted"}'} 'answer without a submission' 'was not accepted'
    Refuses {Read-NotarySubmission 'Conducting pre-submission checks'} 'answer that is not JSON' 'Unreadable notary answer'

    $moved = Join-Path $fixture 'mac/stage'
    New-Item -ItemType Directory -Path $moved | Out-Null
    Set-Content -LiteralPath (Join-Path $moved 'libbeside.dylib') 'runtime'
    $sound = $built + (Load 'LC_ID_DYLIB' 'name' '@loader_path/libown.dylib') + (Load 'LC_LOAD_DYLIB' 'name' '@loader_path/libbeside.dylib') +
        (Load 'LC_LOAD_DYLIB' 'name' '/usr/lib/libSystem.B.dylib')
    Assert-RelocatedMachO (Read-MachOLoadCommands $sound) 'libown.dylib' $moved; $cases++
    Refuses {Assert-RelocatedMachO (Read-MachOLoadCommands ($sound + (Load 'LC_RPATH' 'path' '/opt/homebrew/lib'))) 'libown.dylib' $moved} 'run path left' 'Run path left'
    Refuses {Assert-RelocatedMachO (Read-MachOLoadCommands $sound) 'libother.dylib' $moved} 'identity of another file' 'Install name'
    foreach ($escape in '/opt/homebrew/lib/libx.dylib','@rpath/libbeside.dylib','@loader_path/absent.dylib','@loader_path/../bin/libown.dylib') {
        Refuses {Assert-RelocatedMachO (Read-MachOLoadCommands ($sound + (Load 'LC_LOAD_DYLIB' 'name' $escape))) 'libown.dylib' $moved} "escape $escape" 'escapes the package'
    }

    $revision = 'a' * 40
    Assert-NativeBuildInfo ('{"version":"0.5.0","sourceCommit":"' + $revision + '"}') '0.5.0' $revision; $cases++
    Refuses {Assert-NativeBuildInfo '{"version":"0.5.0","sourceCommit":"aaaaaaa"}' '0.5.0' $revision} 'revision prefix'
    Refuses {Assert-NativeBuildInfo ('{"version":"0.4.0","sourceCommit":"' + $revision + '"}') '0.5.0' $revision} 'version mismatch'
    $build = Join-Path $fixture 'build'
    New-Item -ItemType Directory -Path (Join-Path $build 'CMakeFiles/4.5.1') -Force | Out-Null
    $cache = @("QVN_VERSION:INTERNAL=0.5.0","QVN_SOURCE_COMMIT:STRING=$revision","CMAKE_BUILD_TYPE:STRING=Release",
        'CMAKE_CACHE_MAJOR_VERSION:INTERNAL=4','CMAKE_CACHE_MINOR_VERSION:INTERNAL=5','CMAKE_CACHE_PATCH_VERSION:INTERNAL=1')
    Set-Content -LiteralPath (Join-Path $build 'CMakeCache.txt') $cache
    Set-Content -LiteralPath (Join-Path $build 'CMakeFiles/4.5.1/CMakeCXXCompiler.cmake') @('set(CMAKE_CXX_COMPILER_ID "GNU")','set(CMAKE_CXX_COMPILER_VERSION "16.2.0")')
    $metadata = Read-NativeBuildMetadata $build
    Require ($metadata.SourceCommit -ceq $revision -and $metadata.Compiler.version -ceq '16.2.0') 'Build metadata not preserved'; $cases++
    foreach ($stated in '0.5.0-rc01', '0.5.0-rc99') {
        $cache[0] = "QVN_VERSION:INTERNAL=$stated"; Set-Content -LiteralPath (Join-Path $build 'CMakeCache.txt') $cache
        Require ((Read-NativeBuildMetadata $build).Version -ceq $stated) "Pre-release version not kept: $stated"; $cases++
    }
    foreach ($stated in '0.5.0-rc1', '0.5.0-rc001', '0.5.0-beta', '0.5.0-RC01', '0.5.0-rc01-x', '0.5') {
        $cache[0] = "QVN_VERSION:INTERNAL=$stated"; Set-Content -LiteralPath (Join-Path $build 'CMakeCache.txt') $cache
        Refuses {Read-NativeBuildMetadata $build} "stated version $stated"
    }
    $cache[0] = 'QVN_VERSION:INTERNAL=0.5.0'
    Assert-NativeBuildInfo ('{"version":"0.5.0-rc01","sourceCommit":"' + $revision + '"}') '0.5.0-rc01' $revision; $cases++
    Refuses {Assert-NativeBuildInfo ('{"version":"0.5.0","sourceCommit":"' + $revision + '"}') '0.5.0-rc01' $revision} 'printed version without its suffix'
    $cache[1] += 'extra'; Set-Content -LiteralPath (Join-Path $build 'CMakeCache.txt') $cache
    Refuses {Read-NativeBuildMetadata $build} 'cache revision prefix'

    Require ((Get-VersionSuffix '') -ceq '' -and (Get-VersionSuffix '-rc07') -ceq '-rc07') 'Version suffix not kept'; $cases++
    foreach ($bad in '-rc7', '-rc007', 'rc07', '-beta', '-RC07', '-rc07 ', '+rc07') { Refuses {Get-VersionSuffix $bad} "version suffix $bad" }

    $tsduckRevision = '9c599d7672e22e89954a37295a604e49efea3b52'
    $revisionFile = Join-Path $fixture 'tsduck-revision'
    Refuses {Read-TsduckProducerRevision '' $tsduckRevision} 'no producer revision' 'revision file is required'
    Refuses {Read-TsduckProducerRevision $revisionFile $tsduckRevision} 'absent producer revision file' 'revision file is required'
    Set-Content -LiteralPath $revisionFile '9c599d7'
    Refuses {Read-TsduckProducerRevision $revisionFile $tsduckRevision} 'abbreviated TSDuck revision' 'Unexpected TSDuck producer revision'
    Set-Content -LiteralPath $revisionFile $tsduckRevision
    Require ((Read-TsduckProducerRevision $revisionFile $tsduckRevision) -ceq $tsduckRevision) 'Pinned producer revision not preserved'; $cases++
    Require (Test-WindowsOsLibrary 'KERNEL32.dll') 'Missing known OS library'; $cases++
    Require (Test-WindowsOsLibrary 'api-ms-win-crt-runtime-l1-1-0.dll') 'Missing known API contract'; $cases++
    Require (-not (Test-WindowsOsLibrary 'api-ms-win-fake-l1-1-0.dll')) 'Unknown API set accepted'; $cases++
    Require (Test-WindowsOsLibrary 'API-MS-WIN-CRT-MULTIBYTE-L1-1-0.dll') 'The libc++ runtime''s CRT API set refused'; $cases++
    Require (-not (Test-WindowsOsLibrary 'api-ms-win-crt-invented-l1-1-0.dll')) 'An API set the Universal CRT lacks accepted'; $cases++
    Require (-not (Test-WindowsOsLibrary 'api-ms-win-crt-stdio-l2-1-0.dll')) 'Another contract version of a CRT API set accepted'; $cases++
    Require (-not (Test-WindowsOsLibrary 'vcruntime140.dll')) 'VC runtime incorrectly allowed as OS'; $cases++
    Require (Test-DebugRuntimeName 'msvcp140d_atomic_wait.dll') 'Debug runtime alias accepted'; $cases++
    Require (-not (Test-DebugRuntimeName 'msvcp140_atomic_wait.dll')) 'Release runtime refused'; $cases++
    $one=Join-Path $fixture 'one'; $two=Join-Path $fixture 'two'
    New-Item -ItemType Directory -Path $one,$two | Out-Null
    Set-Content -LiteralPath (Join-Path $one 'runtime.dll') 'first'
    Set-Content -LiteralPath (Join-Path $two 'runtime.dll') 'second'
    Refuses {Resolve-NativeRuntime 'runtime.dll' @($one,$two)} 'basename collision'
    Set-Content -LiteralPath (Join-Path $two 'runtime.dll') 'first'
    Require ((Resolve-NativeRuntime 'runtime.dll' @($one,$two)) -eq (Join-Path $one 'runtime.dll')) 'Equal runtime copies refused'; $cases++
    Refuses {Resolve-NativeRuntime '../outside.dll' @($one)} 'runtime traversal'
    Require ((Resolve-WindowsRuntimeNotice 'libstdc++-6.dll') -eq 'licenses/ucrt-libgcc/COPYING.RUNTIME') 'GNU notice mapping absent'; $cases++
    Refuses {Resolve-WindowsRuntimeNotice 'unknown.dll'} 'unlicensed runtime'
    foreach ($notice in @(@('libc++.dll','clangarm64','licenses/clangarm64-libcxx/LICENSE'), @('libunwind.dll','clangarm64','licenses/clangarm64-libunwind/LICENSE'),
            @('libwinpthread-1.dll','clangarm64','licenses/clangarm64-libwinpthread/COPYING'), @('libcrypto-4-arm64.dll','clangarm64','licenses/clangarm64-openssl/LICENSE'),
            @('libz-1.dll','clang64','licenses/clang64-zlib/LICENSE'), @('zlib1.dll','clangarm64','licenses/msvc-zlib/copyright'))) {
        Require ((Resolve-WindowsRuntimeNotice $notice[0] $notice[1]) -ceq $notice[2]) "Notice of $($notice[0]) under $($notice[1])"; $cases++
    }
    Refuses {Resolve-WindowsRuntimeNotice 'libc++.dll' '../ucrt'} 'licence prefix leaving the licence folder' 'Invalid licence prefix'

    foreach ($row in @(@('UCRT64','win-x64','gcc','x64','x64-windows','Release-Win64','libgcc'), @('CLANG64','win-x64','mingw-clang','x64','x64-windows','Release-Win64','libcxx'),
            @('CLANGARM64','win-arm64','mingw-clang','ARM64','arm64-windows','Release-Arm64','libcxx'))) {
        $environment = Get-WindowsEnvironment $row[0]
        Require ($environment.Rid -ceq $row[1] -and $environment.Preset -ceq $row[2] -and $environment.MsvcPlatform -ceq $row[3] -and
            $environment.VcpkgTriplet -ceq $row[4] -and $environment.TsduckLibrary -ceq $row[5] -and $environment.RuntimeLicences.Contains($row[6])) "Facts of the $($row[0]) environment"; $cases++
    }
    foreach ($unknown in 'ucrt64','MINGW64','') { Refuses {Get-WindowsEnvironment $unknown} "unknown MSYS2 environment '$unknown'" 'Unsupported MSYS2 environment' }
    $cases += & (Join-Path $PSScriptRoot 'windows_builder_contract_tests.ps1') -Source (Split-Path $Module -Parent) -Fixture $fixture

    $producer = Join-Path $fixture 'producer'
    $producerBridge = Join-Path $producer 'src/adapters/tsduck/qvn_tsduck_bridge.dll'
    New-Item -ItemType Directory -Path (Split-Path $producerBridge -Parent) -Force | Out-Null
    Set-Content -LiteralPath $producerBridge 'producer'
    $stagedBridge = Join-Path $fixture 'staged-bridge.dll'
    Set-Content -LiteralPath $stagedBridge 'stale'
    Refuses {Assert-NativeBridgeFile $stagedBridge $producer 'qvn_tsduck_bridge.dll'} 'stale compatible producer bytes' 'Conflicting dependency'
    Set-Content -LiteralPath $stagedBridge 'producer'
    Assert-NativeBridgeFile $stagedBridge $producer 'qvn_tsduck_bridge.dll'; $cases++
    Refuses {Assert-NativeBridgeFile $stagedBridge $producer 'libqvn_tsduck_bridge.dylib'} 'macOS bridge never built' 'build output is missing'
    Set-Content -LiteralPath (Join-Path $producer 'src/adapters/tsduck/libqvn_tsduck_bridge.dylib') 'producer'
    Assert-NativeBridgeFile $stagedBridge $producer 'libqvn_tsduck_bridge.dylib'; $cases++
    $formerSatip = Join-Path $producer 'src/delivery/qvn_satip_bridge.dll'
    New-Item -ItemType Directory -Path (Split-Path $formerSatip -Parent) -Force | Out-Null
    Set-Content -LiteralPath $formerSatip 'producer'
    Refuses {Assert-NativeBridgeFile $stagedBridge $producer 'qvn_satip_bridge.dll'} 'SAT>IP bridge only where the delivery layer once built it' 'build output is missing'
    $producerSatip = Join-Path $producer 'src/adapters/satip/qvn_satip_bridge.dll'
    New-Item -ItemType Directory -Path (Split-Path $producerSatip -Parent) -Force | Out-Null
    Set-Content -LiteralPath $producerSatip 'stale'
    Refuses {Assert-NativeBridgeFile $stagedBridge $producer 'qvn_satip_bridge.dll'} 'stale SAT>IP producer bytes' 'Conflicting dependency'
    Set-Content -LiteralPath $producerSatip 'producer'
    Assert-NativeBridgeFile $stagedBridge $producer 'qvn_satip_bridge.dll'; $cases++

    $sdkFork = Join-Path $fixture 'sdk-fork'
    $sdkStage = Join-Path $fixture 'sdk-stage'
    New-Item -ItemType Directory -Path (Join-Path $sdkFork 'bin/include'), (Join-Path $sdkFork 'bin/Release-x64') | Out-Null
    foreach ($component in 'tscore','tsduck') {
        $headerRoot = Join-Path $sdkFork "src/lib$component"
        New-Item -ItemType Directory -Path $headerRoot | Out-Null
        Set-Content -LiteralPath (Join-Path $headerRoot "${component}Fixture.h") 'header'
        Set-Content -LiteralPath (Join-Path $sdkFork "bin/include/$component.h") 'umbrella header'
        Set-Content -LiteralPath (Join-Path $sdkFork "bin/Release-x64/$component.lib") 'import library'
        Set-Content -LiteralPath (Join-Path $sdkFork "bin/Release-x64/$component.dll") "$component fixture"
    }
    Set-Content -LiteralPath (Join-Path $sdkFork 'bin/Release-x64/tsduck.fixture.names') 'configuration'
    foreach ($name in 'LICENSE.txt','OTHERS.txt') { Set-Content -LiteralPath (Join-Path $sdkFork $name) 'notice' }
    & (Join-Path (Split-Path $Module -Parent) 'ci/stage-tsduck-sdk.ps1') -ForkRoot $sdkFork -Output $sdkStage
    foreach ($component in 'tscore','tsduck') {
        Assert-SameNativeFile (Join-Path $sdkStage "lib/Release-Win64/$component.dll") (Join-Path $sdkFork "bin/Release-x64/$component.dll") "$component runtime beside import library"
        Assert-SameNativeFile (Join-Path $sdkStage "bin/$component.dll") (Join-Path $sdkFork "bin/Release-x64/$component.dll") "$component runtime in bin"
    }
    $cases++
    # An Arm64 host reads the fork's ARM64 output into the folder the installer names Arm64.
    New-Item -ItemType Directory -Path (Join-Path $sdkFork 'bin/Release-ARM64') | Out-Null
    foreach ($component in 'tscore','tsduck') {
        Set-Content -LiteralPath (Join-Path $sdkFork "bin/Release-ARM64/$component.lib") 'arm64 import library'
        Set-Content -LiteralPath (Join-Path $sdkFork "bin/Release-ARM64/$component.dll") "$component arm64 fixture"
    }
    $armStage = Join-Path $fixture 'sdk-stage-arm64'
    & (Join-Path (Split-Path $Module -Parent) 'ci/stage-tsduck-sdk.ps1') -ForkRoot $sdkFork -Output $armStage -Environment CLANGARM64
    foreach ($component in 'tscore','tsduck') {
        Assert-SameNativeFile (Join-Path $armStage "lib/Release-Arm64/$component.dll") (Join-Path $sdkFork "bin/Release-ARM64/$component.dll") "$component Arm64 runtime beside import library"
        Assert-SameNativeFile (Join-Path $armStage "bin/$component.dll") (Join-Path $sdkFork "bin/Release-ARM64/$component.dll") "$component Arm64 runtime in bin"
    }
    Require (-not (Test-Path -LiteralPath (Join-Path $armStage 'lib/Release-Win64'))) 'An Arm64 SDK holds no x64 library folder'; $cases++

    $versions = @('Version definition section', 'Name: GLIBC_2.99', 'Version needs section', 'Name: GLIBC_2.34', 'Name: GLIBC_2.35')
    Require ((Get-GlibcRequirement $versions) -eq [version]'2.35') 'glibc definitions mistaken for needs'; $cases++
    Assert-SystemFloor 'glibc' ([version]'2.35') ([version]'2.35'); $cases++
    Refuses {Assert-SystemFloor 'glibc' ([version]'2.43') ([version]'2.35')} 'glibc newer than floor' 'Required glibc 2.43'
    Refuses {Assert-SystemFloor 'macOS' ([version]'27.0') ([version]'26.0')} 'macOS newer than floor' 'Required macOS 27.0'
    Refuses {Get-GlibcRequirement @('Version needs section','Name: GLIBC_PRIVATE')} 'private glibc symbols'

    $inventory = @(Get-DpkgInventory @("ii `tlibz1`t1.2.11","rc `tremoved`t1","ii `tlibc6:amd64`t2.35"))
    Require ($inventory.Count -eq 2 -and $inventory[0].name -ceq 'libc6:amd64') 'Installed inventory not sorted or filtered'; $cases++
    Refuses {Get-DpkgInventory @("ii `tlibc6`t2.35","ii `tlibc6`t2.36")} 'duplicate installed inventory'
    Refuses {Get-DpkgInventory @("ii `tmissing")} 'malformed installed inventory'
    Refuses {Assert-NativeCheckout $fixture $revision} 'failed git checkout probe'
    if (-not (Get-Command git -CommandType Application -ErrorAction Ignore)) { throw 'The checkout cases need git: pass -Git or put it on PATH' }
    $checkout = Join-Path $fixture 'checkout'
    & git init -q -b master $checkout
    & git -C $checkout -c user.name=Fixture -c user.email=fixture@example.invalid commit -q --allow-empty -m fixture
    $head = (& git -C $checkout rev-parse HEAD).Trim()
    Assert-NativeCheckout $checkout $head; $cases++
    foreach ($index in 1..6) { Set-Content -LiteralPath (Join-Path $checkout "stray-$index.txt") 'untracked' }
    Refuses {Assert-NativeCheckout $checkout $head} 'untracked files beside the revision' 'provenance claim: \?\? stray-1\.txt; .*stray-5\.txt and 1 more$'

    $requirements = Read-ElfRequirements @(' 0x1 (NEEDED) Shared library: [libexample.so]',' 0x1 (NEEDED) Shared library: [libc.so.6]') @(' [Requesting program interpreter: /lib64/ld-linux-x86-64.so.2]')
    $paths = @('linux-vdso.so.1 (0x123)','libexample.so => /outside/libexample.so (0x123)','libc.so.6 => /lib/libc.so.6 (0x123)','/lib64/ld-linux-x86-64.so.2 (0x123)')
    $resolved = @(Resolve-ElfDependencies $requirements $paths 'linux-x64' $true)
    Require ($resolved.Count -eq 2 -and @($resolved | Where-Object system).Count -eq 1) 'DT_NEEDED resolution incomplete'; $cases++
    Refuses {Read-ElfRequirements @(' 0x1 (NEEDED) Shared library: [/outside/libexample.so]') @()} 'absolute DT_NEEDED'
    Refuses {Resolve-ElfDependencies $requirements ($paths + '/outside/hidden.so (0x123)') 'linux-x64' $true} 'unmapped absolute loader entry'
    Refuses {Resolve-ElfDependencies $requirements ($paths | Where-Object {$_ -notmatch '^libexample'}) 'linux-x64' $true} 'unresolved needed name'
    Refuses {Resolve-ElfDependencies $requirements $paths 'linux-arm64' $true} 'wrong ELF interpreter'
    $loaderNeeded = Read-ElfRequirements @(' 0x1 (NEEDED) Shared library: [ld-linux-x86-64.so.2]',' 0x1 (NEEDED) Shared library: [libc.so.6]') @()
    $loaderResolved = @(Resolve-ElfDependencies $loaderNeeded @('libc.so.6 => /lib/libc.so.6 (0x123)','/lib64/ld-linux-x86-64.so.2 (0x123)') 'linux-x64' $false)
    Require ($loaderResolved.Count -eq 2 -and @($loaderResolved | Where-Object { $_.system -and $_.name -ceq 'ld-linux-x86-64.so.2' -and $_.path -ceq '/lib64/ld-linux-x86-64.so.2' }).Count -eq 1) 'A library naming the loader is not answered by the loader line'; $cases++
    Refuses {Resolve-ElfDependencies $loaderNeeded @('libc.so.6 => /lib/libc.so.6 (0x123)') 'linux-x64' $false} 'loader named but not mapped'
    Require (-not (Test-LinuxSystemLibrary 'ld-linux-armhf.so.3') -and -not (Test-LinuxSystemLibrary 'ld-linux-x86-64.so') -and (Test-LinuxSystemLibrary 'ld-linux-aarch64.so.1')) 'Loader names outside the packaged machines are taken as system libraries'; $cases++
    Refuses {Assert-RelocatedElfClosure $resolved $fixture} 'escaped relocated ELF library'
    Set-Content -LiteralPath (Join-Path $fixture 'libexample.so') 'runtime'
    Assert-RelocatedElfClosure @(@{name='libexample.so';path=(Join-Path $fixture 'libexample.so');system=$false}) $fixture; $cases++

    $destination=Join-Path $fixture 'win-x64'
    $stage=New-NativePackageStage $destination
    try { Set-Content -LiteralPath (Join-Path $stage 'partial') 'partial'; throw 'fixture failure' }
    catch { }
    finally { Remove-NativePackageStage $stage $destination }
    Require (-not (Test-Path -LiteralPath $destination) -and -not (Test-Path -LiteralPath $stage)) 'Failed stage remained'; $cases++
    $stage=New-NativePackageStage $destination
    Set-Content -LiteralPath (Join-Path $stage 'qvntuner.exe') 'runtime'
    Set-Content -LiteralPath (Join-Path $stage 'LICENSE') 'notice'
    $hostEntry=Entry $stage 'qvntuner.exe'
    $noticeEntry=Entry $stage 'LICENSE'
    $manifest=[ordered]@{repository='https://github.com/quventv/qvntunerlib';files=@($hostEntry,$noticeEntry);
        closure=@([ordered]@{path='qvntuner.exe';sha256=$hostEntry.sha256;licence='LICENSE'})}
    $manifestPath=Join-Path $stage 'manifest.json'
    Refuses {Assert-NativeManifest $stage @('qvntuner.exe')} 'missing manifest'
    $manifest | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $manifestPath
    Assert-NativeManifest $stage @('qvntuner.exe'); $cases++
    $manifest.closure[0].licence='missing'
    $manifest | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $manifestPath
    Refuses {Assert-NativeManifest $stage @('qvntuner.exe')} 'missing licence'
    $manifest.closure[0].licence='LICENSE'
    $manifest | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $manifestPath
    Set-Content -LiteralPath (Join-Path $stage 'extra') 'unexpected'
    Refuses {Assert-NativeManifest $stage @('qvntuner.exe')} 'extra file'
    Remove-Item -LiteralPath (Join-Path $stage 'extra')
    Set-Content -LiteralPath (Join-Path $stage 'qvntuner.exe') 'tampered'
    Refuses {Assert-NativeManifest $stage @('qvntuner.exe')} 'tampered runtime'
    Set-Content -LiteralPath (Join-Path $stage 'qvntuner.exe') 'runtime'
    Assert-NativeManifest $stage @('qvntuner.exe')
    Complete-NativePackageStage $stage $destination
    Require ((Test-Path -LiteralPath $destination) -and -not (Test-Path -LiteralPath $stage)) 'Atomic publish failed'; $cases++
    Assert-HostedDriverVersion 'qvnusbdvb 0.2.2' '0.2.2'; $cases++
    Refuses {Assert-HostedDriverVersion 'qvnusbdvb 0.2.1' '0.2.2'} 'a driver of another version' 'version mismatch'
    Refuses {Assert-HostedDriverVersion 'usage: qvnusbdvb probe' '0.2.2'} 'a program that prints its usage' 'version mismatch'
    Refuses {Assert-HostedDriverVersion '' '0.2.2'} 'a program that says nothing' 'version mismatch'
    Refuses {Assert-HostedDriverVersion 'qvnusbdvb 0.2.2' '0.2'} 'an expected value that is no version' 'is not a version'
    $named = Join-Path $fixture 'builder-paths'
    New-Item -ItemType Directory -Path $named | Out-Null
    [IO.File]::WriteAllBytes((Join-Path $named 'clean.bin'), [Text.Encoding]::ASCII.GetBytes('built at /opt/none/src/main.cpp'))
    Assert-NoBuilderPaths $named @('/Users/', '/work/tree'); $cases++
    [IO.File]::WriteAllBytes((Join-Path $named 'named.bin'), [byte[]](0, 1) + [Text.Encoding]::ASCII.GetBytes('x /Users/someone/src/main.cpp') + [byte[]](0))
    Refuses {Assert-NoBuilderPaths $named @('/Users/')} 'a path that names a user' 'building machine'
    Remove-Item -LiteralPath (Join-Path $named 'named.bin')
    [IO.File]::WriteAllBytes((Join-Path $named 'wide.bin'), [byte[]](1) + [Text.Encoding]::Unicode.GetBytes('C:\Users\someone\src') + [byte[]](0, 0))
    Refuses {Assert-NoBuilderPaths $named @('C:\Users\')} 'a UTF-16 path that names a user' 'building machine'
    Remove-Item -LiteralPath (Join-Path $named 'wide.bin')
    [IO.File]::WriteAllBytes((Join-Path $named 'other.bin'), [Text.Encoding]::ASCII.GetBytes('C:/work/tree/src/main.cpp'))
    Refuses {Assert-NoBuilderPaths $named @('C:\work\tree')} 'a path written with the other separator' 'building machine'
    Refuses {Assert-NoBuilderPaths $named @('/work/tree', 'C:/work/tree/src')} 'a path found in a file of the package' 'other.bin'
    $encoded = Join-Path $fixture 'encoded-builder-paths'
    New-Item -ItemType Directory -Path $encoded | Out-Null
    $encodedFile = Join-Path $encoded 'dependency.dll'
    foreach ($encoding in @([Text.Encoding]::UTF8, [Text.Encoding]::Unicode, [Text.Encoding]::Latin1)) {
        foreach ($sample in @(
            @{ Text='c:\users\ANDRÉ\src\file.cpp'; Prefix='C:\Users\André' },
            @{ Text='c:/users/ANDRÉ/src/file.cpp'; Prefix='C:\Users\André' },
            @{ Text='\\SERVER\SHARE\équipe\file.cpp'; Prefix='\\server\share\équipe' },
            @{ Text='/work/équipe/src/file.cpp'; Prefix='/work/équipe' }
        )) {
            [IO.File]::WriteAllBytes($encodedFile, [byte[]](255, 0, 1) + $encoding.GetBytes($sample.Text) + [byte[]](0, 255))
            Refuses {Assert-NoBuilderPaths $encoded @($sample.Prefix)} "a $($encoding.WebName) builder path in a dependency" 'dependency.dll'
        }
    }
    foreach ($encoding in @([Text.Encoding]::UTF8, [Text.Encoding]::Unicode)) {
        foreach ($offset in @(65520, 65535, 65536)) {
            [IO.File]::WriteAllBytes($encodedFile, [byte[]]::new($offset) + $encoding.GetBytes('c:/users/ΔΟΚΙΜΉ/src/file.cpp'))
            Refuses {Assert-NoBuilderPaths $encoded @('C:\Users\δοκιμή')} "a $($encoding.WebName) path across the read boundary at $offset" 'building machine'
        }
    }
    $longPrefix = 'C:\Users\' + ((([string][char]0x023a) * 100 + '\') * 20)
    $longPath = 'c:/users/' + ((([string][char]0x2c65) * 100 + '/') * 20) + 'file.cpp'
    foreach ($sample in @(@{Encoding=[Text.Encoding]::UTF8; Offset=60536}, @{Encoding=[Text.Encoding]::Unicode; Offset=65535})) {
        [IO.File]::WriteAllBytes($encodedFile, [byte[]]::new($sample.Offset) + $sample.Encoding.GetBytes($longPath))
        Refuses {Assert-NoBuilderPaths $encoded @($longPrefix)} 'a long path whose case-equivalent UTF-8 bytes need a wider overlap' 'building machine'
    }
    [IO.File]::WriteAllBytes($encodedFile, [Text.Encoding]::UTF8.GetBytes('/WORK/équipe/src/file.cpp C:/Users/other/src'))
    Assert-NoBuilderPaths $encoded @('/work/équipe', 'C:\Users\André'); $cases++
    [IO.File]::WriteAllBytes($encodedFile, [Text.Encoding]::Unicode.GetBytes('/WORK/équipe/src/file.cpp'))
    Assert-NoBuilderPaths $encoded @('/work/équipe'); $cases++
    [IO.File]::WriteAllBytes($encodedFile, [byte[]]::new(0))
    Assert-NoBuilderPaths $encoded @('C:\Users\André'); $cases++
    $hiddenFile = Join-Path $encoded '.hidden.bin'
    [IO.File]::WriteAllBytes($hiddenFile, [Text.Encoding]::UTF8.GetBytes('C:/Users/André/src'))
    if ($IsWindows) { [IO.File]::SetAttributes($hiddenFile, [IO.FileAttributes]::Hidden) }
    Refuses {Assert-NoBuilderPaths $encoded @('C:\Users\André')} 'a builder path in a hidden file' '\.hidden.bin'
    if ($IsWindows) { [IO.File]::SetAttributes($hiddenFile, [IO.FileAttributes]::Normal) }
    foreach ($encoding in @([Text.Encoding]::UTF8, [Text.Encoding]::Unicode)) {
        foreach ($sample in @('D:\uSeRs\other-builder\src\file.cpp', 'e:/USERS/other-builder/src/file.cpp')) {
            [IO.File]::WriteAllBytes($hiddenFile, $encoding.GetBytes($sample))
            Refuses {Assert-NoBuilderPaths $encoded @(':\Users\')} 'a precompiled dependency from another profile' '\.hidden.bin'
        }
    }
    [IO.File]::WriteAllBytes($hiddenFile, [Text.Encoding]::ASCII.GetBytes('C:/Users/private-builder/src'))
    Refuses {Assert-NoBuilderPaths $encoded @('C:/Users/private-builder')} 'a refusal that exposes the builder identity' '^A path of the building machine is in the package: \.hidden.bin$'
    [IO.File]::WriteAllBytes($hiddenFile, [Text.Encoding]::UTF8.GetBytes('D:/opt/UsersGuide.txt \\server\public\guide.txt'))
    Assert-NoBuilderPaths $encoded @(':\Users\', '\\server\builders\private'); $cases++
    & {
        $packageText = Get-Content -LiteralPath (Join-Path (Split-Path $Module -Parent) 'PackageNative.ps1') -Raw
        $tokens = $null; $errors = $null
        $packageAst = [Management.Automation.Language.Parser]::ParseInput($packageText, [ref]$tokens, [ref]$errors)
        $start = @($packageAst.FindAll({param($node) $node -is [Management.Automation.Language.AssignmentStatementAst] -and
            $node.Left -is [Management.Automation.Language.VariableExpressionAst] -and $node.Left.VariablePath.UserPath -ceq 'builderPaths'}, $true))[0].Extent.StartOffset
        $finish = @($packageAst.FindAll({param($node) $node -is [Management.Automation.Language.CommandAst] -and
            $node.GetCommandName() -ceq 'Assert-NoBuilderPaths'}, $true))[0].Extent.EndOffset
        Require ($errors.Count -eq 0 -and $finish -gt $start) 'Cannot resolve the production privacy gate'
        # The gate of the package, run as on Linux whatever system runs it.
        $linuxGate = [scriptblock]::Create($packageText.Substring($start, $finish - $start).Replace('$IsLinux', '$true').Replace('$IsMacOS', '$false').Replace('$IsWindows', '$false'))
        $container = Join-Path $fixture 'linux-container-paths'
        New-Item -ItemType Directory -Path $container | Out-Null
        $containerFile = Join-Path $container 'qvntuner'
        $root = '/src'; $build = '/work/a/build'; $folder = $container
        [IO.File]::WriteAllBytes($containerFile, [Text.Encoding]::ASCII.GetBytes("./src/host/main.cpp`0../src/crypto/engine.c`0/work/a/build/src/adapters/hdhomerun`0/work/b/build/vcpkg_installed/x64-linux/lib/engines-3"))
        & $linuxGate; $script:cases++
        [IO.File]::WriteAllBytes($containerFile, [Text.Encoding]::ASCII.GetBytes("./src/host/main.cpp`0/home/someone/src/host/main.cpp"))
        Refuses {& $linuxGate} 'a Linux package that names the home folder of a person' 'building machine'
        [IO.File]::WriteAllBytes($containerFile, [Text.Encoding]::ASCII.GetBytes("/root/qvn/build/src/adapters"))
        Refuses {& $linuxGate} 'a Linux package built in the folder of the superuser' 'building machine'
        $root = '/home/builder/qvn'; $build = '/home/builder/qvn/build'
        [IO.File]::WriteAllBytes($containerFile, [Text.Encoding]::UTF8.GetBytes('/home/builder/qvn/src/host/main.cpp'))
        # Only the needle /home/ names this path now that the tree and the build folder are no needle on Linux.
        Refuses {& $linuxGate} 'a Linux package built outside the container, under the folder of a person' 'building machine'
    }
    if ($IsWindows) {
        & {
            $packageText = Get-Content -LiteralPath (Join-Path (Split-Path $Module -Parent) 'PackageNative.ps1') -Raw
            $tokens = $null; $errors = $null
            $packageAst = [Management.Automation.Language.Parser]::ParseInput($packageText, [ref]$tokens, [ref]$errors)
            $start = @($packageAst.FindAll({param($node) $node -is [Management.Automation.Language.AssignmentStatementAst] -and
                $node.Left -is [Management.Automation.Language.VariableExpressionAst] -and $node.Left.VariablePath.UserPath -ceq 'builderPaths'}, $true))[0].Extent.StartOffset
            $finish = @($packageAst.FindAll({param($node) $node -is [Management.Automation.Language.CommandAst] -and
                $node.GetCommandName() -ceq 'Assert-NoBuilderPaths'}, $true))[0].Extent.EndOffset
            Require ($errors.Count -eq 0 -and $finish -gt $start) 'Cannot resolve the production privacy gate'
            $root = 'C:\producer'; $build = 'C:\producer\build'; $folder = $encoded
            [IO.File]::WriteAllBytes($hiddenFile, [Text.Encoding]::Unicode.GetBytes('z:/users/other-builder/dependency.cpp'))
            Refuses {& ([scriptblock]::Create($packageText.Substring($start, $finish - $start)))} 'the package caller misses another builder profile' 'building machine'
        }
    }
    $shell=(Get-Process -Id $PID).Path
    Refuses {Invoke-NativeProbe $shell @('-NoProfile','-Command','Start-Sleep -Seconds 30') 100} 'probe deadline' 'timed out'
    # A shell that has to start gets a wide deadline.
    Refuses {Invoke-NativeProbe $shell @('-NoProfile','-Command','[Console]::Write("x" * 5000)') 15000} 'stdout ceiling' 'ceiling'
    Refuses {Invoke-NativeProbe $shell @('-NoProfile','-Command','[Console]::Error.Write("x" * 5000)') 15000} 'stderr ceiling' 'ceiling'
    $pidFile = Join-Path $fixture 'retained-child.pid'
    $command = @'
$info = [Diagnostics.ProcessStartInfo]::new('__SHELL__')
$info.UseShellExecute = $false
$info.CreateNoWindow = $true
$info.ArgumentList.Add('-NoProfile')
$info.ArgumentList.Add('-Command')
$info.ArgumentList.Add('Start-Sleep -Seconds 30')
$child = [Diagnostics.Process]::Start($info)
. '__IDENTITY__'
[IO.File]::WriteAllText('__PID__', ($child.Id.ToString() + ':' + (Get-FixtureStartIdentity $child).ToString()))
exit 0
'@
    $command = $command.Replace('__SHELL__', $shell.Replace("'", "''")).Replace('__PID__', $pidFile.Replace("'", "''")).Replace('__IDENTITY__', $identityScript.Replace("'", "''"))
    Refuses {Invoke-NativeProbe $shell @('-NoProfile','-Command',$command) 8000} 'retained inherited pipe' 'timed out'
    Require (Test-Path -LiteralPath $pidFile) 'Retained pipe fixture never launched its child'
    $identity = (Get-Content -LiteralPath $pidFile -Raw).Split(':')
    Require ($identity.Count -eq 2 -and $identity[0] -match '^\d+$' -and $identity[1] -match '^\d+$') 'Invalid retained child identity'
    $remaining = Get-Process -Id ([int]$identity[0]) -ErrorAction SilentlyContinue
    if ($remaining) {
        try {
            $owned = $false
            try {
                $null = $remaining.Handle
                $owned = -not $remaining.HasExited -and (Get-FixtureStartIdentity $remaining) -eq [long]$identity[1] -and
                    $remaining.MainModule.FileName -eq $shell
            } catch {
                if (-not $remaining.HasExited) { throw }
            }
            if ($owned -and -not $remaining.WaitForExit(1000)) {
                $remaining.Kill(); $null = $remaining.WaitForExit(2000)
                throw 'Retained probe child survived its job or process group'
            }
        } finally { $remaining.Dispose() }
    }
    $cases++
    "Native package contracts: $cases cases passed"
} finally {
    $resolved=(Resolve-Path -LiteralPath $fixture).Path
    $comparison=if($IsWindows){[StringComparison]::OrdinalIgnoreCase}else{[StringComparison]::Ordinal}
    if (-not $resolved.StartsWith($parent + [IO.Path]::DirectorySeparatorChar,$comparison) -or
        (Split-Path $resolved -Leaf) -notmatch '^package-contract-[0-9a-f]{32}$') { throw 'Unsafe fixture cleanup' }
    Remove-Item -LiteralPath $resolved -Recurse -Force
}
