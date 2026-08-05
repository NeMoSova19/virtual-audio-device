#Requires -RunAsAdministrator

param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",
    [string]$PackageDirectory
)

$ErrorActionPreference = "Stop"
$repositoryRoot = Split-Path -Parent $PSScriptRoot
if (-not $PackageDirectory) {
    $PackageDirectory = Join-Path $repositoryRoot "x64\$Configuration\package"
}

$resolvedPackage = (Resolve-Path -LiteralPath $PackageDirectory).Path
$verificationScript = Join-Path $PSScriptRoot "verify-signed-driver.ps1"
$infPath = Join-Path $resolvedPackage "VirtualAudioDriver.inf"

& $verificationScript -Configuration $Configuration -PackageDirectory $resolvedPackage

Write-Host "Adding the trusted package to the Windows driver store..."
& pnputil.exe /add-driver $infPath /install
if ($LASTEXITCODE -ne 0) {
    throw "pnputil failed with exit code $LASTEXITCODE."
}

Write-Host "Trusted Virtual Audio Device package installed."
Write-Host "BitLocker, Secure Boot, BCD and certificate stores were not changed."
