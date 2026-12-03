param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",
    [string]$QtRoot = $env:VADQtRoot,
    [switch]$SmokeTest
)

$ErrorActionPreference = "Stop"
if (!$QtRoot) {
    $QtRoot = Join-Path $env:LOCALAPPDATA 'Qt/6.10.3/msvc2022_64'
}
$QtRoot = (Resolve-Path -LiteralPath $QtRoot).ProviderPath
$repositoryRoot = Split-Path -Parent $PSScriptRoot
$application = Join-Path $repositoryRoot "out\$Configuration\x64\VirtualAudioApp.exe"
$suffix = if ($Configuration -eq 'Debug') { 'd' } else { '' }
$qtCore = Join-Path $QtRoot "bin\Qt6Core$suffix.dll"
$platform = if ($SmokeTest -and $env:QT_QPA_PLATFORM -eq 'offscreen') { 'qoffscreen' } else { 'qwindows' }
$platformPlugin = Join-Path $QtRoot "plugins\platforms\$platform$suffix.dll"

foreach ($requiredFile in @($application, $qtCore, $platformPlugin)) {
    if (-not (Test-Path -LiteralPath $requiredFile)) {
        throw "Required application runtime file was not found: $requiredFile"
    }
}

$env:PATH = "$(Join-Path $QtRoot 'bin');$env:PATH"
$env:QT_PLUGIN_PATH = Join-Path $QtRoot "plugins"

if ($SmokeTest) {
    $snapshot = Join-Path ([IO.Path]::GetTempPath()) "vad-smoke-$([guid]::NewGuid()).png"
    try {
        $process = Start-Process -FilePath $application -ArgumentList ('"--smoke-screenshot={0}"' -f $snapshot) -WorkingDirectory $repositoryRoot -WindowStyle Hidden -PassThru
        if (!$process.WaitForExit(15000)) {
            Stop-Process -Id $process.Id -ErrorAction SilentlyContinue
            throw "VirtualAudioApp smoke test timed out."
        }
        if ($process.ExitCode -eq 0 -and !(Test-Path -LiteralPath $snapshot -PathType Leaf)) {
            throw "GUI smoke did not render. Close any running Virtual Audio Device instance before testing."
        }
    } finally {
        [IO.File]::Delete($snapshot)
    }
} else {
    $process = Start-Process -FilePath $application -WorkingDirectory $repositoryRoot -Wait -PassThru
}
if ($process.ExitCode -ne 0) {
    throw "VirtualAudioApp exited with code $($process.ExitCode)."
}
