param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",
    [string]$QtRoot = $env:VADQtRoot
)

$ErrorActionPreference = "Stop"
if (!$QtRoot) {
    $QtRoot = Join-Path $env:LOCALAPPDATA 'Qt/6.10.3/msvc2022_64'
}
$repositoryRoot = Split-Path -Parent $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$kitRoot = "${env:ProgramFiles(x86)}\Windows Kits\10"

if (-not (Test-Path -LiteralPath $vswhere)) {
    throw "vswhere.exe was not found."
}

$visualStudio = & $vswhere -latest -products * -requires Component.Microsoft.Windows.DriverKit -property installationPath
if (-not $visualStudio) {
    throw "Visual Studio with the WDK component was not found."
}

$requiredFiles = @(
    "$kitRoot\Include\10.0.28000.0\km\portcls.h",
    "$kitRoot\Lib\10.0.28000.0\km\x64\portcls.lib",
    "$kitRoot\bin\10.0.28000.0\x64\stampinf.exe",
    "$QtRoot\bin\Qt6Core.dll",
    "$QtRoot\bin\Qt6Widgets.dll",
    "$QtRoot\lib\Qt6Core.lib",
    "$QtRoot\lib\Qt6Widgets.lib",
    "$QtRoot\lib\Qt6EntryPoint.lib",
    "$QtRoot\plugins\platforms\qwindows.dll"
)

foreach ($file in $requiredFiles) {
    if (-not (Test-Path -LiteralPath $file)) {
        throw "Required toolchain file was not found: $file"
    }
}

$msbuild = Join-Path $visualStudio "MSBuild\Current\Bin\amd64\MSBuild.exe"
$solution = Join-Path $repositoryRoot "VirtualAudioDevice.sln"
$env:VADQtRoot = $QtRoot

& $msbuild $solution /t:Build "/p:Configuration=$Configuration" /p:Platform=x64 /m /nr:false /v:minimal
if ($LASTEXITCODE -ne 0) {
    throw "MSBuild failed with exit code $LASTEXITCODE."
}

$env:PATH = "$QtRoot\bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$QtRoot\plugins"
$env:QT_QPA_PLATFORM = "offscreen"
$smokeTest = Join-Path $repositoryRoot "out\$Configuration\x64\QtCompatibilitySmoke.exe"

& $smokeTest
if ($LASTEXITCODE -ne 0) {
    throw "Qt compatibility smoke test failed with exit code $LASTEXITCODE."
}

$virtualAudioApp = Join-Path $repositoryRoot "out\$Configuration\x64\VirtualAudioApp.exe"
$appProcess = Start-Process -FilePath $virtualAudioApp -ArgumentList "--smoke-test" -WindowStyle Hidden -Wait -PassThru
if ($appProcess.ExitCode -ne 0) {
    throw "VirtualAudioApp smoke test failed with exit code $($appProcess.ExitCode)."
}

$lifecycleTests = Join-Path $repositoryRoot "out\$Configuration\x64\DeviceLifecycleTests.exe"
& $lifecycleTests
if ($LASTEXITCODE -ne 0) {
    throw "Device lifecycle tests failed with exit code $LASTEXITCODE."
}

$audioEngineTests = Join-Path $repositoryRoot "out\$Configuration\x64\AudioEngineTests.exe"
& $audioEngineTests
if ($LASTEXITCODE -ne 0) {
    throw "Audio engine tests failed with exit code $LASTEXITCODE."
}

$serviceProbe = Join-Path $repositoryRoot "out\$Configuration\x64\ServiceIpcProbe.exe"
& $serviceProbe enable
if ($LASTEXITCODE -ne 65) {
    throw "ServiceIpcProbe safety guard returned $LASTEXITCODE instead of 65."
}

$serviceExecutable = Join-Path $repositoryRoot "out\$Configuration\x64\VirtualAudioService.exe"
& $serviceExecutable
if ($LASTEXITCODE -ne 1063) {
    throw "Direct service launch returned $LASTEXITCODE instead of ERROR_FAILED_SERVICE_CONTROLLER_CONNECT (1063)."
}

Write-Host "MSVC v145, Windows SDK/WDK 28000, Qt 6.10.3 and lifecycle/IPC/GUI/WASAPI probe targets are ready."
