param(
    [switch]$BuildOnly
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

# Keep a full log without changing native stdout/stderr or exit-code handling.
$logPath = Join-Path $PSScriptRoot 'DCC-I-Windows-build.log'
$transcriptStarted = $false
$logReady = $false
$previousCompilerTail = [Environment]::GetEnvironmentVariable('_CL_', 'Process')
$previousBuildParallelism = [Environment]::GetEnvironmentVariable('CMAKE_BUILD_PARALLEL_LEVEL', 'Process')

function Get-DCCIWindowsSourceFingerprint {
    $root = $PSScriptRoot.TrimEnd([char[]]'\/')
    $inputs = @(Get-ChildItem -LiteralPath (Join-Path $root 'Source') -Recurse -File)
    foreach ($name in @('CMakeLists.txt', 'Build-DCC-I-Windows.ps1', 'DCC-I-Windows.iss', 'vendor\JUCE-9.0.2.tar.gz')) {
        $inputs += Get-Item -LiteralPath (Join-Path $root $name)
    }
    $entries = foreach ($sourceFile in ($inputs | Sort-Object FullName)) {
        $relative = $sourceFile.FullName.Substring($root.Length + 1).Replace('\', '/')
        $hash = (Get-FileHash -LiteralPath $sourceFile.FullName -Algorithm SHA256).Hash
        "$relative $hash"
    }
    $digest = [Security.Cryptography.SHA256]::Create()
    try {
        $bytes = [Text.Encoding]::UTF8.GetBytes(($entries -join "`n"))
        return [BitConverter]::ToString($digest.ComputeHash($bytes)).Replace('-', '')
    } finally { $digest.Dispose() }
}

function Show-BuildFailure([string]$message) {
    Write-Host ''
    Write-Host 'DCC-I BUILD FAILED' -ForegroundColor Red
    Write-Host $message -ForegroundColor Red
    if ($logReady -and (Test-Path -LiteralPath $logPath -PathType Leaf)) {
        $lines = @(Get-Content -LiteralPath $logPath -ErrorAction SilentlyContinue)
        # Report the first compiler/linker/CMake error, not the final wrapper
        # exception or earlier nonfatal "warning C4996" messages.
        $pattern = '(?i)\b(?:fatal\s+)?error\s+(?:C\d{4}|LNK\d{4}|MSB\d{4})\b|^\s*CMake Error\b|^\s*Error on line\s+\d+\b'
        for ($i = 0; $i -lt $lines.Count; ++$i) {
            if ($lines[$i] -match $pattern) {
                Write-Host ''
                Write-Host 'FIRST BUILD ERROR:' -ForegroundColor Yellow
                $end = [Math]::Min($lines.Count - 1, $i + 12)
                $lines[$i..$end] | ForEach-Object { Write-Host $_ }
                break
            }
        }
        Write-Host ''
        Write-Host "Full build log: $logPath"
        Write-Host 'Send this log if you need help with the failure.'
    }
}

try {
    try {
        Start-Transcript -LiteralPath $logPath -Force -ErrorAction Stop | Out-Null
        $transcriptStarted = $true
        $logReady = $true
        Write-Host "Saving the build log to $logPath"
    } catch {
        Write-Warning "Build logging could not start: $($_.Exception.Message)"
    }

if ([Environment]::OSVersion.Platform -ne [PlatformID]::Win32NT) {
    throw 'Build this Windows x64 version on a Windows PC or Windows VM.'
}

# JUCE's /MP can multiply the outer MSBuild job count. _CL_ is appended
# after the command line, so this also bounds the configure-time juceaide
# build. Keep Release optimisation and LTO; restore the caller's environment.
$env:_CL_ = "$previousCompilerTail /MP1".Trim()
$env:CMAKE_BUILD_PARALLEL_LEVEL = '1'

$projectDir = $PSScriptRoot
$buildDir = Join-Path $projectDir 'build-windows-dcci'
$cmake = Get-Command 'cmake.exe' -ErrorAction Stop

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere)) {
    throw 'Visual Studio Installer was not found. Install Visual Studio 2022 or 2026 with Desktop development with C++.'
}
$vsJson = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -format json
if ($LASTEXITCODE -ne 0) { throw 'Visual Studio detection failed.' }
$installations = @($vsJson | ConvertFrom-Json)
if ($installations.Count -eq 0) {
    throw 'No C++ toolchain found. In Visual Studio Installer, select Modify and install Desktop development with C++ and the Windows SDK.'
}
$installation = $installations[0]
$major = ([version]$installation.installationVersion).Major
if ($major -eq 18) { $generator = 'Visual Studio 18 2026' }
elseif ($major -eq 17) { $generator = 'Visual Studio 17 2022' }
else { throw "Unsupported Visual Studio version: $($installation.installationVersion). Use 2022 or 2026." }
$cmakeHelp = & $cmake.Source --help
if ($LASTEXITCODE -ne 0) { throw 'CMake could not run.' }
if (-not (($cmakeHelp -join "`n").Contains($generator))) {
    throw "$generator is not supported by this CMake. Visual Studio 2026 requires CMake 4.2 or newer on PATH. Update CMake, then reopen this launcher."
}
Write-Host "Using $generator at $($installation.installationPath)"

# Retain an existing build rather than mixing different CMake generators.
$cache = Join-Path $buildDir 'CMakeCache.txt'
if (Test-Path -LiteralPath $cache) {
    $cachedGenerator = Select-String -LiteralPath $cache -Pattern '^CMAKE_GENERATOR:INTERNAL=(.*)$'
    $cachedSource = Select-String -LiteralPath $cache -Pattern '^CMAKE_HOME_DIRECTORY:INTERNAL=(.*)$'
    $sourceMoved = $false
    if ($cachedSource) {
        $oldSource = [IO.Path]::GetFullPath($cachedSource.Matches[0].Groups[1].Value).TrimEnd([char[]]'\/')
        $newSource = [IO.Path]::GetFullPath($projectDir).TrimEnd([char[]]'\/')
        $sourceMoved = $oldSource -ine $newSource
    }
    if ($sourceMoved -or ($cachedGenerator -and $cachedGenerator.Matches[0].Groups[1].Value -ne $generator)) {
        $backup = "$buildDir.previous-$([DateTime]::Now.ToString('yyyyMMdd-HHmmss-fff'))"
        Move-Item -LiteralPath $buildDir -Destination $backup
        Write-Host "Previous build kept at $backup. Creating a new build for $generator."
    }
}


function Invoke-Checked([string]$program, [string[]]$arguments) {
    & $program @arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$program exited with code $LASTEXITCODE. No new installer was created. See DCC-I-Windows-build.log."
    }
}

$candidates = @(
    (Join-Path $projectDir 'JUCE'),
    (Join-Path (Split-Path $projectDir -Parent) 'JUCE'),
    (Join-Path (Join-Path $env:USERPROFILE 'Downloads') 'JUCE-9.0.2'),
    (Join-Path (Join-Path $env:USERPROFILE 'Downloads') 'JUCE')
)
$juceSource = $null
foreach ($candidate in $candidates) {
    if ((Test-Path -LiteralPath (Join-Path $candidate 'CMakeLists.txt') -PathType Leaf) -and
        (Test-Path -LiteralPath (Join-Path $candidate 'modules\juce_core\juce_core.h') -PathType Leaf)) {
        $juceSource = $candidate
        break
    }
}
if (-not $juceSource) {
    $juceSource = Join-Path $buildDir 'juce-original'
    New-Item -ItemType Directory -Path $juceSource -Force | Out-Null
    Invoke-Checked 'tar.exe' @('-xzf', (Join-Path $projectDir 'vendor\JUCE-9.0.2.tar.gz'), '--strip-components=1', '-C', $juceSource)
}

# Patch only our private build copy of JUCE. The original downloaded source
# remains untouched, as in the macOS kit.
$patchedJuce = Join-Path $buildDir 'juce-dcci-src'
$patchedHeader = Join-Path $patchedJuce 'modules\juce_core\juce_core.h'
if (-not (Test-Path -LiteralPath $patchedHeader -PathType Leaf)) {
    if (Test-Path -LiteralPath $patchedJuce) {
        throw "An incomplete JUCE build copy exists at $patchedJuce. Move it aside and retry; no installed files were changed."
    }
    New-Item -ItemType Directory -Path $patchedJuce -Force | Out-Null
    Write-Host "Copying JUCE source from $juceSource into the build folder..."
    Get-ChildItem -LiteralPath $juceSource -Force |
        Copy-Item -Destination $patchedJuce -Recurse -Force
    if (-not (Test-Path -LiteralPath $patchedHeader -PathType Leaf)) {
        throw 'The local JUCE copy is incomplete. No installer was created.'
    }
}

Invoke-Checked $cmake.Source @("-DDCCI_JUCE_SOURCE=$patchedJuce", '-P', (Join-Path $projectDir 'Source\PatchJUCETrackIndex.cmake'))
Invoke-Checked $cmake.Source @("-DDCCI_JUCE_SOURCE=$patchedJuce", '-P', (Join-Path $projectDir 'Source\PatchJUCEWindowsClipping.cmake'))

Write-Host 'Configuring DCCI 2.0.3 for Windows x64...'
Invoke-Checked $cmake.Source @(
    '-S', $projectDir, '-B', $buildDir,
    '-G', $generator, '-A', 'x64',
    "-DCMAKE_GENERATOR_INSTANCE=$($installation.installationPath)",
    "-DFETCHCONTENT_SOURCE_DIR_JUCE=$patchedJuce",
    '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded$<$<CONFIG:Debug>:Debug>'
)

Write-Host 'Building DCC-I VST3, app, scanner and REAPER bridge...'
$sourceFingerprint = Get-DCCIWindowsSourceFingerprint
$receipt = Join-Path $buildDir 'DCCI-Windows-build.sha256'
$cleanBuild = -not (Test-Path -LiteralPath $receipt -PathType Leaf)
if (-not $cleanBuild) {
    $cleanBuild = (Get-Content -LiteralPath $receipt -Raw).Trim() -ne $sourceFingerprint
}
if (Test-Path -LiteralPath $receipt) { Remove-Item -LiteralPath $receipt -Force }
$buildArguments = @(
    '--build', $buildDir, '--config', 'Release',
    '--target', 'DCCI_VST3', 'DCCI_Standalone', 'DCCIScanWorker', 'DCCIReaperBridge',
    '--parallel', '1'
)
if ($cleanBuild) {
    Write-Host 'Source changed or no verified Windows build exists. Rebuilding all compiled targets.'
    $buildArguments += '--clean-first'
}
Invoke-Checked $cmake.Source $buildArguments

$bundle = Join-Path $buildDir 'DCCI_artefacts\Release\VST3\DCC-I.vst3'
$standalone = Join-Path $buildDir 'DCCI_artefacts\Release\Standalone\DCC-I.exe'
$worker = Join-Path $buildDir 'DCCIScanWorker_artefacts\Release\DCCIScanWorker.exe'
$bridge = Join-Path $buildDir 'Release\reaper_dcci.dll'

if (-not (Test-Path -LiteralPath $bundle -PathType Container) -or
    -not (Get-ChildItem -LiteralPath $bundle -Recurse -Filter '*.vst3' -File | Select-Object -First 1)) {
    throw "Windows VST3 bundle is incomplete: $bundle"
}
if (-not (Test-Path -LiteralPath $standalone -PathType Leaf) -or
    -not (Test-Path -LiteralPath $worker -PathType Leaf) -or
    -not (Test-Path -LiteralPath $bridge -PathType Leaf)) {
    throw 'The standalone app, isolated scanner or REAPER extension is missing. Nothing was packaged.'
}
Invoke-Checked $worker @('--self-test')
if ((Get-DCCIWindowsSourceFingerprint) -ne $sourceFingerprint) {
    throw 'DCC-I source changed during compilation. Run the launcher again; nothing was packaged.'
}
Set-Content -LiteralPath $receipt -Value $sourceFingerprint -Encoding ASCII

Write-Host "Standalone app: $standalone"
Write-Host "VST3 bundle: $bundle"
Write-Host "Isolated scanner: $worker"
if ($BuildOnly) {
    Write-Host 'Build-only requested. No installer was created or installed.'
    exit 0
}

$compiler = Get-Command 'ISCC.exe' -ErrorAction SilentlyContinue
if ($compiler) {
    $iscc = $compiler.Source
} else {
    $iscc = $null
    foreach ($programFiles in @(${env:ProgramFiles(x86)}, $env:ProgramFiles)) {
        if (-not $programFiles) { continue }
        foreach ($version in @('Inno Setup 7', 'Inno Setup 6')) {
            $candidate = Join-Path $programFiles "$version\ISCC.exe"
            if (Test-Path -LiteralPath $candidate -PathType Leaf) {
                $iscc = $candidate
                break
            }
        }
        if ($iscc) { break }
    }
}
if (-not $iscc) {
    throw 'Inno Setup 6.3+ or 7 was not found. Install it from https://jrsoftware.org/isdl.php and rerun this script to create the installer .exe.'
}

Invoke-Checked $iscc @((Join-Path $projectDir 'DCC-I-Windows.iss'))
$installer = Join-Path $projectDir 'DCC-I-2.0.3-Windows-x64-Setup.exe'
if (-not (Test-Path -LiteralPath $installer -PathType Leaf)) {
    throw 'Inno Setup exited successfully, but the Windows installer was not found.'
}
Write-Host "Windows installer created: $installer"
Write-Host 'Quit your DAW and standalone app before running the installer. Then rescan VST3 in your DAW.'

} catch {
    $failure = $_
    if ($transcriptStarted) {
        Stop-Transcript -ErrorAction SilentlyContinue | Out-Null
        $transcriptStarted = $false
    }
    try { Show-BuildFailure $failure.Exception.Message }
    catch { Write-Host "Build failed. $($failure.Exception.Message)" -ForegroundColor Red }
    throw $failure
} finally {
    [Environment]::SetEnvironmentVariable('_CL_', $previousCompilerTail, 'Process')
    [Environment]::SetEnvironmentVariable('CMAKE_BUILD_PARALLEL_LEVEL', $previousBuildParallelism, 'Process')
    if ($transcriptStarted) { Stop-Transcript -ErrorAction SilentlyContinue | Out-Null }
}
