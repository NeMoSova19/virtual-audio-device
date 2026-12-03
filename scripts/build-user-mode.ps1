param(
    [ValidateSet('App', 'Engine', 'Service', 'Tests', 'UserMode')]
    [string]$Target = 'UserMode',
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release',
    [string]$WindowsSdkVersion = '10.0.28000.0',
    [string]$QtRoot = $env:VADQtRoot,
    [switch]$RunTests
)

$ErrorActionPreference = 'Stop'
if ($RunTests -and $Target -notin 'Tests', 'UserMode') {
    throw '-RunTests requires -Target Tests or UserMode.'
}

$repository = Split-Path -Parent $PSScriptRoot
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
if (!(Test-Path -LiteralPath $vswhere -PathType Leaf)) {
    throw 'Install Visual Studio 2026 or its Build Tools with Desktop development with C++.'
}
$msbuild = & $vswhere -latest -products '*' -version '[18.0,19.0)' `
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
    -find 'MSBuild/Current/Bin/amd64/MSBuild.exe' | Select-Object -First 1
if (!$msbuild) {
    throw 'Visual Studio 2026 MSBuild and the x64 MSVC toolset are required.'
}

$projects = @{
    App = @('src/app/VirtualAudioApp.vcxproj')
    Engine = @('src/audio_engine/VirtualAudioEngine.vcxproj')
    Service = @('src/service/VirtualAudioService.vcxproj')
    Tests = @(
        'tests/unit/AudioEngineTests.vcxproj'
        'tests/unit/DeviceLifecycleTests.vcxproj'
        'tests/integration/LoopbackRecorder.vcxproj'
        'tests/integration/WasapiLoopbackProbe.vcxproj'
        'tests/integration/ServiceIpcProbe.vcxproj'
    )
}
$needsQt = $Target -in 'App', 'UserMode'
if ($needsQt -and !$QtRoot) {
    $QtRoot = Join-Path $env:LOCALAPPDATA 'Qt/6.10.3/msvc2022_64'
}
$properties = @("/p:Configuration=$Configuration", '/p:Platform=x64', "/p:WindowsTargetPlatformVersion=$WindowsSdkVersion")
if ($needsQt) {
    $QtRoot = (Resolve-Path -LiteralPath $QtRoot -ErrorAction Stop).ProviderPath
    $properties += "/p:VADQtRoot=$QtRoot"
}

$targets = if ($Target -eq 'UserMode') {
    $projects.App + $projects.Service + $projects.Tests + 'tests/toolchain/qt_smoke/QtCompatibilitySmoke.vcxproj'
} else {
    $projects[$Target]
}
foreach ($project in $targets) {
    & $msbuild (Join-Path $repository $project) @properties /m /nr:false /v:minimal
    if ($LASTEXITCODE -ne 0) {
        throw "MSBuild failed for $project (exit $LASTEXITCODE)."
    }
}

if ($RunTests) {
    $output = Join-Path $repository "out/$Configuration/x64"
    foreach ($test in 'AudioEngineTests', 'DeviceLifecycleTests') {
        & (Join-Path $output "$test.exe")
        if ($LASTEXITCODE -ne 0) { throw "$test failed (exit $LASTEXITCODE)." }
    }
    & (Join-Path $output 'ServiceIpcProbe.exe') enable
    if ($LASTEXITCODE -ne 65) { throw 'ServiceIpcProbe safety guard failed.' }
    if ($needsQt) {
        $env:PATH = "$(Join-Path $QtRoot 'bin');$env:PATH"
        $env:QT_PLUGIN_PATH = Join-Path $QtRoot 'plugins'
        $env:QT_QPA_PLATFORM = 'offscreen'
        & (Join-Path $output 'QtCompatibilitySmoke.exe')
        if ($LASTEXITCODE -ne 0) { throw 'Qt compatibility smoke failed.' }
        & (Join-Path $PSScriptRoot 'run-app.ps1') -Configuration $Configuration -QtRoot $QtRoot -SmokeTest
    }
}
