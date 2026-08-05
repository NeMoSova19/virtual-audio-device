param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"
$repositoryRoot = Split-Path -Parent $PSScriptRoot

if (-not $SkipBuild) {
    & (Join-Path $PSScriptRoot "build-driver.ps1") -Configuration $Configuration
}

$packageDirectory = Join-Path $repositoryRoot "x64\$Configuration\package"
$driverPdb = Join-Path $repositoryRoot "driver\VirtualAudioDriver\Main\x64\$Configuration\VirtualAudioDriver.pdb"
$submissionDirectory = Join-Path $repositoryRoot "x64\$Configuration\submission"
$diskDirectory = Join-Path $submissionDirectory "Disk1"
$ddfPath = Join-Path $submissionDirectory "VirtualAudioDevice-Attestation-x64.ddf"
$cabName = "VirtualAudioDevice-Attestation-x64.cab"
$cabPath = Join-Path $diskDirectory $cabName

$submissionFiles = @(
    [pscustomobject]@{ Source = Join-Path $packageDirectory "VirtualAudioDriver.inf"; Destination = "VirtualAudioDriver.inf" },
    [pscustomobject]@{ Source = Join-Path $packageDirectory "VirtualAudioDriver.sys"; Destination = "VirtualAudioDriver.sys" },
    [pscustomobject]@{ Source = Join-Path $packageDirectory "virtualaudiodriver.cat"; Destination = "virtualaudiodriver.cat" },
    [pscustomobject]@{ Source = $driverPdb; Destination = "VirtualAudioDriver.pdb" }
)

foreach ($file in $submissionFiles) {
    if (-not (Test-Path -LiteralPath $file.Source -PathType Leaf)) {
        throw "Required attestation submission file was not found: $($file.Source)"
    }
}

$makeCab = (Get-Command makecab.exe -ErrorAction Stop).Source
New-Item -ItemType Directory -Path $submissionDirectory -Force | Out-Null

$ddfLines = @(
    ".OPTION EXPLICIT",
    ".Set CabinetFileCountThreshold=0",
    ".Set FolderFileCountThreshold=0",
    ".Set FolderSizeThreshold=0",
    ".Set MaxCabinetSize=0",
    ".Set MaxDiskFileCount=0",
    ".Set MaxDiskSize=0",
    ".Set CompressionType=MSZIP",
    ".Set Cabinet=on",
    ".Set Compress=on",
    ".Set CabinetNameTemplate=$cabName",
    ".Set DiskDirectoryTemplate=Disk1",
    ".Set DestinationDir=VirtualAudioDevice"
)

foreach ($file in $submissionFiles) {
    $ddfLines += '"' + $file.Source + '" "' + $file.Destination + '"'
}

Set-Content -LiteralPath $ddfPath -Value $ddfLines -Encoding Ascii

Push-Location $submissionDirectory
try {
    & $makeCab /F $ddfPath
    if ($LASTEXITCODE -ne 0) {
        throw "makecab failed with exit code $LASTEXITCODE."
    }
} finally {
    Pop-Location
}

if (-not (Test-Path -LiteralPath $cabPath -PathType Leaf)) {
    throw "Expected attestation CAB was not created: $cabPath"
}

$cabHash = (Get-FileHash -LiteralPath $cabPath -Algorithm SHA256).Hash
Write-Host "Attestation CAB prepared: $cabPath"
Write-Host "SHA256: $cabHash"
Write-Host "CAB contents use the VirtualAudioDevice subfolder (x64 only)."
Write-Host "The CAB is not ready for upload until its owner signs it with an EV certificate registered in Hardware Dev Center."
Write-Host "No driver, certificate, BitLocker, Secure Boot or BCD settings were changed."
