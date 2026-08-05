param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release"
)

$ErrorActionPreference = "Stop"
$repositoryRoot = Split-Path -Parent $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"

if (-not (Test-Path -LiteralPath $vswhere)) {
    throw "vswhere.exe was not found."
}

$visualStudio = & $vswhere -latest -products * -requires Component.Microsoft.Windows.DriverKit -property installationPath
if (-not $visualStudio) {
    throw "Visual Studio with the WDK component was not found."
}

$msbuild = Join-Path $visualStudio "MSBuild\Current\Bin\amd64\MSBuild.exe"
$packageProject = Join-Path $repositoryRoot "driver\package\package.VcxProj"

if (-not (Test-Path -LiteralPath $msbuild)) {
    throw "64-bit MSBuild was not found: $msbuild"
}

& $msbuild $packageProject /t:Build "/p:Configuration=$Configuration" /p:Platform=x64 /m /nr:false /v:minimal
if ($LASTEXITCODE -ne 0) {
    throw "Driver build failed with exit code $LASTEXITCODE."
}

$packageDirectory = Join-Path $repositoryRoot "x64\$Configuration\package"
$requiredArtifacts = @(
    "VirtualAudioDriver.inf",
    "VirtualAudioDriver.sys",
    "virtualaudiodriver.cat"
)

foreach ($artifact in $requiredArtifacts) {
    $artifactPath = Join-Path $packageDirectory $artifact
    if (-not (Test-Path -LiteralPath $artifactPath)) {
        throw "Expected driver artifact was not found: $artifactPath"
    }
}

Write-Host "Driver package is ready: $packageDirectory"
