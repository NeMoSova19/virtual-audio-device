param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",
    [string]$QtRoot = "$env:LOCALAPPDATA\Qt\6.10.3\msvc2022_64",
    [switch]$SmokeTest
)

$ErrorActionPreference = "Stop"
$repositoryRoot = Split-Path -Parent $PSScriptRoot
$application = Join-Path $repositoryRoot "out\$Configuration\x64\VirtualAudioApp.exe"
$qtCore = Join-Path $QtRoot "bin\Qt6Core.dll"
$platformPlugin = Join-Path $QtRoot "plugins\platforms\qwindows.dll"

foreach ($requiredFile in @($application, $qtCore, $platformPlugin)) {
    if (-not (Test-Path -LiteralPath $requiredFile)) {
        throw "Required application runtime file was not found: $requiredFile"
    }
}

$env:PATH = "$(Join-Path $QtRoot 'bin');$env:PATH"
$env:QT_PLUGIN_PATH = Join-Path $QtRoot "plugins"

if ($SmokeTest) {
    $process = Start-Process -FilePath $application -ArgumentList "--smoke-test" -WorkingDirectory $repositoryRoot -WindowStyle Hidden -Wait -PassThru
} else {
    $process = Start-Process -FilePath $application -WorkingDirectory $repositoryRoot -Wait -PassThru
}
if ($process.ExitCode -ne 0) {
    throw "VirtualAudioApp exited with code $($process.ExitCode)."
}
