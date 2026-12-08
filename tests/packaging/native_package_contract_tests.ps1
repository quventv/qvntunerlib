param([Parameter(Mandatory)] [string] $Module, [Parameter(Mandatory)] [string] $Work)
$ErrorActionPreference = 'Stop'
Import-Module $Module -Force
$identityScript = Join-Path $PSScriptRoot '../support/process_identity.ps1'
. $identityScript
$parent = (Resolve-Path -LiteralPath $Work).Path
$fixture = Join-Path $parent ('package-contract-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $fixture | Out-Null
$cases = 0
function Require([bool] $Condition, [string] $Message) {
    if (-not $Condition) { throw $Message }
}
function Refuses([scriptblock] $Action, [string] $Name, [string] $Expected = '') {
    $refused = $false
    try { & $Action | Out-Null } catch {
        if ($Expected -and $_.Exception.Message -notmatch $Expected) { throw "Wrong refusal for $($Name): $($_.Exception.Message)" }
        $refused = $true
    }
    Require $refused "Accepted hostile package case: $Name"
    $script:cases++
}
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

    $revision = 'a' * 40
    Assert-NativeBuildInfo ('{"version":"0.5.0","sourceCommit":"' + $revision + '"}') '0.5.0' $revision; $cases++
    Refuses {Assert-NativeBuildInfo '{"version":"0.5.0","sourceCommit":"aaaaaaa"}' '0.5.0' $revision} 'revision prefix'
    Refuses {Assert-NativeBuildInfo ('{"version":"0.4.0","sourceCommit":"' + $revision + '"}') '0.5.0' $revision} 'version mismatch'
    $build = Join-Path $fixture 'build'
    New-Item -ItemType Directory -Path (Join-Path $build 'CMakeFiles/4.5.1') -Force | Out-Null
    $cache = @("CMAKE_PROJECT_VERSION:STATIC=0.5.0","QVN_SOURCE_COMMIT:STRING=$revision","CMAKE_BUILD_TYPE:STRING=Release",
        'CMAKE_CACHE_MAJOR_VERSION:INTERNAL=4','CMAKE_CACHE_MINOR_VERSION:INTERNAL=5','CMAKE_CACHE_PATCH_VERSION:INTERNAL=1')
    Set-Content -LiteralPath (Join-Path $build 'CMakeCache.txt') $cache
    Set-Content -LiteralPath (Join-Path $build 'CMakeFiles/4.5.1/CMakeCXXCompiler.cmake') @('set(CMAKE_CXX_COMPILER_ID "GNU")','set(CMAKE_CXX_COMPILER_VERSION "16.2.0")')
    $metadata = Read-NativeBuildMetadata $build
    Require ($metadata.SourceCommit -ceq $revision -and $metadata.Compiler.version -ceq '16.2.0') 'Build metadata not preserved'; $cases++
    $cache[1] += 'extra'; Set-Content -LiteralPath (Join-Path $build 'CMakeCache.txt') $cache
    Refuses {Read-NativeBuildMetadata $build} 'cache revision prefix'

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

    $producer = Join-Path $fixture 'producer'
    $producerBridge = Join-Path $producer 'src/adapters/tsduck/qvn_tsduck_bridge.dll'
    New-Item -ItemType Directory -Path (Split-Path $producerBridge -Parent) -Force | Out-Null
    Set-Content -LiteralPath $producerBridge 'producer'
    $stagedBridge = Join-Path $fixture 'staged-bridge.dll'
    Set-Content -LiteralPath $stagedBridge 'stale'
    Refuses {Assert-NativeBridgeFile $stagedBridge $producer 'qvn_tsduck_bridge.dll'} 'stale compatible producer bytes' 'Conflicting dependency'
    Set-Content -LiteralPath $stagedBridge 'producer'
    Assert-NativeBridgeFile $stagedBridge $producer 'qvn_tsduck_bridge.dll'; $cases++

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

    $versions = @('Version definition section', 'Name: GLIBC_2.99', 'Version needs section', 'Name: GLIBC_2.34', 'Name: GLIBC_2.35')
    Require ((Get-GlibcRequirement $versions) -eq [version]'2.35') 'glibc definitions mistaken for needs'; $cases++
    Assert-GlibcFloor ([version]'2.35') ([version]'2.35'); $cases++
    Refuses {Assert-GlibcFloor ([version]'2.43') ([version]'2.35')} 'glibc newer than floor'
    Refuses {Get-GlibcRequirement @('Version needs section','Name: GLIBC_PRIVATE')} 'private glibc symbols'

    $inventory = @(Get-DpkgInventory @("ii `tlibz1`t1.2.11","rc `tremoved`t1","ii `tlibc6:amd64`t2.35"))
    Require ($inventory.Count -eq 2 -and $inventory[0].name -ceq 'libc6:amd64') 'Installed inventory not sorted or filtered'; $cases++
    Refuses {Get-DpkgInventory @("ii `tlibc6`t2.35","ii `tlibc6`t2.36")} 'duplicate installed inventory'
    Refuses {Get-DpkgInventory @("ii `tmissing")} 'malformed installed inventory'
    Refuses {Assert-NativeCheckout $fixture $revision} 'failed git checkout probe'

    $requirements = Read-ElfRequirements @(' 0x1 (NEEDED) Shared library: [libexample.so]',' 0x1 (NEEDED) Shared library: [libc.so.6]') @(' [Requesting program interpreter: /lib64/ld-linux-x86-64.so.2]')
    $paths = @('linux-vdso.so.1 (0x123)','libexample.so => /outside/libexample.so (0x123)','libc.so.6 => /lib/libc.so.6 (0x123)','/lib64/ld-linux-x86-64.so.2 (0x123)')
    $resolved = @(Resolve-ElfDependencies $requirements $paths 'linux-x64' $true)
    Require ($resolved.Count -eq 2 -and @($resolved | Where-Object system).Count -eq 1) 'DT_NEEDED resolution incomplete'; $cases++
    Refuses {Read-ElfRequirements @(' 0x1 (NEEDED) Shared library: [/outside/libexample.so]') @()} 'absolute DT_NEEDED'
    Refuses {Resolve-ElfDependencies $requirements ($paths + '/outside/hidden.so (0x123)') 'linux-x64' $true} 'unmapped absolute loader entry'
    Refuses {Resolve-ElfDependencies $requirements ($paths | Where-Object {$_ -notmatch '^libexample'}) 'linux-x64' $true} 'unresolved needed name'
    Refuses {Resolve-ElfDependencies $requirements $paths 'linux-arm64' $true} 'wrong ELF interpreter'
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
    $manifest=[ordered]@{repository='https://github.com/nickayl/qvntunerlib';files=@($hostEntry,$noticeEntry);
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
    $shell=(Get-Process -Id $PID).Path
    if ($IsMacOS) {
        Refuses {Invoke-NativeProbe $shell @('-NoProfile','-Command','exit 0')} 'unsupported probe producer' 'not yet proved on this OS'
        "Native package contracts: $cases cases passed (macOS probe publication intentionally refused)"
        return
    }
    Refuses {Invoke-NativeProbe $shell @('-NoProfile','-Command','Start-Sleep -Seconds 30') 100} 'probe deadline' 'timed out'
    Refuses {Invoke-NativeProbe $shell @('-NoProfile','-Command','[Console]::Write("x" * 5000)') 3000} 'stdout ceiling' 'ceiling'
    Refuses {Invoke-NativeProbe $shell @('-NoProfile','-Command','[Console]::Error.Write("x" * 5000)') 3000} 'stderr ceiling' 'ceiling'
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
    Refuses {Invoke-NativeProbe $shell @('-NoProfile','-Command',$command) 2000} 'retained inherited pipe' 'timed out'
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
